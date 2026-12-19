// The CPU reference step: storage, the fixed step, retirement, the budget, the state hash and the cost.
#include <catch2/catch_test_macros.hpp>

#include "log/output.h"
#include "os/os.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

namespace
{

EmitterDesc BallisticDesc()
{
    EmitterDesc d;
    d.capacity = 1;
    d.seed = 1;
    d.lifetime = {1000.0f, 1000.0f};
    d.spawn.rate = 64.0f;
    d.speed = {2.0f, 2.0f};
    d.size = {0.5f, 0.5f};
    return d;
}

StepParams Params64()
{
    StepParams p;
    p.steps_per_second = 64;
    p.gravity = Vec3(0.0f, -8.0f, 0.0f);
    return p;
}

CpuEmitterState Make(const EmitterDesc& d)
{
    CpuEmitterState s;
    REQUIRE(CpuEmitterState::Create(d, &s) == Status::Ok);
    return s;
}

// The three scenes below are pinned: a change to the step or to the draws must change them on purpose.
// A fountain: a steady stream with gravity and mixed lifetimes, the ring never full.
EmitterDesc FountainDesc()
{
    EmitterDesc d;
    d.capacity = 600;
    d.seed = 0xf0u;
    d.lifetime = {1.0f, 2.0f};
    d.spawn.rate = 200.0f;
    d.speed = {3.0f, 5.0f};
    d.angular_velocity = {-1.0f, 1.0f};
    d.size = {0.05f, 0.15f};
    d.start_rotation = {0.0f, 3.0f};
    d.colour_min = {0.5f, 0.5f, 0.5f, 0.5f};
    d.colour_max = {1.0f, 1.0f, 1.0f, 1.0f};
    d.speed_over_life = Curve::Linear(1.0f, 0.5f);
    return d;
}

// A dense stream into a small ring: the ring wraps, fills and drops.
EmitterDesc DenseDesc()
{
    EmitterDesc d;
    d.capacity = 37;
    d.seed = 7;
    d.lifetime = {0.2f, 3.0f};
    d.spawn.rate = 500.0f;
    d.speed = {0.0f, 2.0f};
    return d;
}

u64 Run(const EmitterDesc& d, u32 steps, const StepParams& p)
{
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < steps; ++i)
    {
        StepEmitter(&s, d, p);
    }
    return StateHash(s);
}

}  // namespace

TEST_CASE("CpuStep: a particle follows the semi-implicit ballistic path exactly", "[particles][cpu]")
{
    // dt = 1/64 and g = -8 make every value a binary fraction: the float sums are exact, the closed form is too.
    const EmitterDesc d = BallisticDesc();
    const StepParams p = Params64();
    CpuEmitterState s = Make(d);
    StepEmitter(&s, d, p);  // the particle is born at the end of this step
    REQUIRE(s.buffer.count == 1);
    const u32 n = 128;  // two seconds
    for (u32 i = 0; i < n; ++i)
    {
        StepEmitter(&s, d, p);
    }
    const f32 dt = 1.0f / 64.0f;
    const f32 expected = 2.0f * dt * static_cast<f32>(n) - 8.0f * dt * dt * static_cast<f32>(n) * (n + 1) * 0.5f;
    const u32 slot = s.buffer.Slot(0);
    CHECK(s.buffer.position_y[slot] == expected);
    CHECK(s.buffer.position_x[slot] == 0.0f);
    CHECK(s.buffer.position_z[slot] == 0.0f);
    CHECK(s.buffer.age[slot] == 2.0f);
    CHECK(s.buffer.velocity_y[slot] == 2.0f - 8.0f * dt * static_cast<f32>(n));
    // The continuous parabola differs from the step's path by g*dt*t/2, which the guide states.
    const f32 continuous = 2.0f * 2.0f - 4.0f * 4.0f;
    CHECK(Abs(s.buffer.position_y[slot] - continuous) < 8.0f * dt * 2.0f * 0.5f + 1e-5f);
}

TEST_CASE("CpuStep: the speed curve is a factor on the base velocity", "[particles][cpu]")
{
    EmitterDesc d = BallisticDesc();
    d.speed_over_life = Curve::Constant(0.5f);
    StepParams p = Params64();
    p.gravity = Vec3(0.0f, 0.0f, 0.0f);
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < 65; ++i)
    {
        StepEmitter(&s, d, p);
    }
    // Born at the end of step 1, 64 integrations of 2 m/s * 0.5 at dt 1/64: one metre.
    CHECK(s.buffer.position_y[s.buffer.Slot(0)] == 1.0f);
}

TEST_CASE("CpuStep: a particle retires when its age reaches its lifetime, from the front", "[particles][cpu]")
{
    EmitterDesc d;
    d.capacity = 100;
    d.lifetime = {0.25f, 0.25f};
    d.spawn.rate = 64.0f;  // one per step
    StepParams p;
    p.steps_per_second = 64;
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < 200; ++i)
    {
        StepEmitter(&s, d, p);
    }
    // Each lives 16 steps: one is born per step, so the window holds 16 once the first retires.
    CHECK(s.buffer.count == 16);
    CHECK(s.buffer.LiveCount() == 16);
    CHECK(s.stats.spawned == 200);
    CHECK(s.stats.retired == 200 - 16);
    CHECK(s.stats.dropped == 0);
    // The window is in spawn order.
    for (u32 i = 1; i < s.buffer.count; ++i)
    {
        CHECK(s.buffer.spawn_index[s.buffer.Slot(i)] == s.buffer.spawn_index[s.buffer.Slot(i - 1)] + 1);
    }
}

TEST_CASE("CpuStep: a short-lived particle behind a long-lived one is flagged dead and skipped", "[particles][cpu]")
{
    const EmitterDesc d = DenseDesc();
    StepParams p;
    CpuEmitterState s = Make(d);
    bool saw_hole = false;
    for (u32 i = 0; i < 300; ++i)
    {
        StepEmitter(&s, d, p);
        if (s.buffer.LiveCount() < s.buffer.count)
        {
            saw_hole = true;
        }
    }
    CHECK(saw_hole);
    // The hash covers the live particles only: flagging a live one dead changes it, and a dead one does not count.
    const u64 before = StateHash(s);
    bool found_dead = false;
    bool found_live = false;
    for (u32 i = 0; i < s.buffer.count; ++i)
    {
        const u32 slot = s.buffer.Slot(i);
        if ((s.buffer.flags[slot] & kParticleDead) != 0 && !found_dead)
        {
            s.buffer.position_x[slot] += 1.0f;  // a dead particle's fields are not hashed
            found_dead = true;
        }
    }
    REQUIRE(found_dead);
    CHECK(StateHash(s) == before);
    for (u32 i = 0; i < s.buffer.count && !found_live; ++i)
    {
        const u32 slot = s.buffer.Slot(i);
        if ((s.buffer.flags[slot] & kParticleDead) == 0)
        {
            s.buffer.position_x[slot] += 1.0f;
            found_live = true;
        }
    }
    REQUIRE(found_live);
    CHECK(StateHash(s) != before);
}

TEST_CASE("CpuStep: 10 per second at 60 steps a second spawns on every sixth step, exactly", "[particles][cpu]")
{
    EmitterDesc d;
    d.capacity = 100;
    d.lifetime = {100.0f, 100.0f};
    d.spawn.rate = 10.0f;
    StepParams p;
    CpuEmitterState s = Make(d);
    for (u32 step = 1; step <= 600; ++step)
    {
        StepEmitter(&s, d, p);
        CHECK(s.stats.spawned == step / 6);
    }
}

TEST_CASE("CpuStep: a rate of 1000 per second makes 10000 particles in ten seconds to within one", "[particles][cpu]")
{
    EmitterDesc d;
    d.capacity = 20000;
    d.lifetime = {100.0f, 100.0f};
    d.spawn.rate = 1000.0f;
    StepParams p;
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < 600; ++i)
    {
        StepEmitter(&s, d, p);
    }
    CHECK(s.stats.spawned == 10000);
    d.spawn.rate = 0.0f;
    CpuEmitterState idle = Make(d);
    for (u32 i = 0; i < 60; ++i)
    {
        StepEmitter(&idle, d, p);
    }
    CHECK(idle.stats.spawned == 0);
}

TEST_CASE("CpuStep: the frame rate does not change the state", "[particles][cpu][determinism]")
{
    const EmitterDesc d = FountainDesc();
    StepParams p;
    p.max_steps_per_update = 8;
    const u64 total = 2000000000ull;
    u64 hashes[3] = {};
    const u64 frames[3] = {16666667ull, 6944444ull, 33333333ull};
    for (u32 k = 0; k < 3; ++k)
    {
        CpuEmitterState s = Make(d);
        u64 done = 0;
        while (done < total)
        {
            const u64 f = total - done < frames[k] ? total - done : frames[k];
            AdvanceEmitter(&s, d, p, f);
            done += f;
        }
        CHECK(s.step == 120);
        hashes[k] = StateHash(s);
    }
    CHECK(hashes[0] == hashes[1]);
    CHECK(hashes[0] == hashes[2]);
    CHECK(hashes[0] == Run(d, 120, p));
}

TEST_CASE("CpuStep: a frame longer than the step cap drops the rest and counts it", "[particles][cpu]")
{
    const EmitterDesc d = FountainDesc();
    StepParams p;
    p.max_steps_per_update = 4;
    CpuEmitterState s = Make(d);
    CHECK(AdvanceEmitter(&s, d, p, 1000000000ull) == 4);
    CHECK(s.step == 60);
    CHECK(s.stats.skipped_steps == 56);
    CHECK(AdvanceEmitter(&s, d, p, 0) == 0);
    // A frame shorter than a step runs nothing and keeps its time.
    CHECK(AdvanceEmitter(&s, d, p, 10000000ull) == 0);
    CHECK(AdvanceEmitter(&s, d, p, 10000000ull) == 1);
    // The clock cannot overflow.
    AdvanceEmitter(&s, d, p, 0xFFFFFFFFFFFFFFFFull);
    AdvanceEmitter(&s, d, p, 0xFFFFFFFFFFFFFFFFull);
    CHECK(s.clock_nanos == 0xFFFFFFFFFFFFFFFFull);
}

TEST_CASE("CpuStep: a fractional rate is rounded to the nearest 1/65536 and carried", "[particles][cpu]")
{
    EmitterDesc d;
    d.capacity = 100;
    d.lifetime = {100.0f, 100.0f};
    d.spawn.rate = 0.5f;
    StepParams p;
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < 600; ++i)
    {
        StepEmitter(&s, d, p);
    }
    CHECK(s.stats.spawned == 5);
}

TEST_CASE("CpuStep: a full ring drops the spawns and never the oldest particle", "[particles][cpu][budget]")
{
    EmitterDesc d;
    d.capacity = 10;
    d.lifetime = {3600.0f, 3600.0f};
    d.spawn.rate = 1000000.0f;
    StepParams p;
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < 120; ++i)
    {
        StepEmitter(&s, d, p);
    }
    CHECK(s.buffer.count == 10);
    CHECK(s.stats.spawned == 10);
    CHECK(s.stats.dropped > 1000000);
    for (u32 i = 0; i < 10; ++i)
    {
        CHECK(s.buffer.spawn_index[s.buffer.Slot(i)] == i);  // the first ten are still the oldest
    }
}

TEST_CASE("CpuStep: a hostile description is refused, never allocated", "[particles][cpu][budget]")
{
    EmitterDesc d;
    d.lifetime = {1.0e9f, 1.0e9f};
    CpuEmitterState s;
    CHECK(CpuEmitterState::Create(d, &s) == Status::InvalidParam);
    CHECK(s.buffer.capacity == 0);
    d = EmitterDesc();
    d.capacity = 0;
    CHECK(CpuEmitterState::Create(d, &s) == Status::InvalidParam);
    d.capacity = kMaxEmitterParticles + 1;
    CHECK(CpuEmitterState::Create(d, &s) == Status::InvalidParam);
    ParticleBuffer b;
    CHECK(ParticleBuffer::Create(0, &b) == Status::InvalidParam);
    CHECK(ParticleBuffer::Create(0xFFFFFFFFu, &b) == Status::InvalidParam);
}

TEST_CASE("CpuStep: the ring wraps and the window stays in spawn order", "[particles][cpu]")
{
    const EmitterDesc d = DenseDesc();
    StepParams p;
    CpuEmitterState s = Make(d);
    bool wrapped = false;
    for (u32 i = 0; i < 400; ++i)
    {
        StepEmitter(&s, d, p);
        if (s.buffer.first + s.buffer.count > s.buffer.capacity)
        {
            wrapped = true;
        }
        for (u32 k = 1; k < s.buffer.count; ++k)
        {
            REQUIRE(s.buffer.spawn_index[s.buffer.Slot(k)] == s.buffer.spawn_index[s.buffer.Slot(k - 1)] + 1);
        }
    }
    CHECK(wrapped);
    CHECK(s.stats.dropped > 0);
}

TEST_CASE("CpuStep: the look applies the size curve, the alpha curve and the gradient", "[particles][cpu]")
{
    EmitterDesc d;
    d.capacity = 4;
    d.lifetime = {1.0f, 1.0f};
    d.spawn.rate = 64.0f;
    d.size = {2.0f, 2.0f};
    d.colour_min = {1.0f, 0.5f, 0.25f, 1.0f};
    d.colour_max = {1.0f, 0.5f, 0.25f, 1.0f};
    d.size_over_life = Curve::Linear(1.0f, 0.0f);
    d.alpha_over_life = Curve::Linear(1.0f, 0.0f);
    REQUIRE(d.colour_over_life.Add(0.0f, {1.0f, 1.0f, 1.0f, 1.0f}) == Status::Ok);
    REQUIRE(d.colour_over_life.Add(1.0f, {0.0f, 1.0f, 1.0f, 1.0f}) == Status::Ok);
    StepParams p;
    p.steps_per_second = 64;
    CpuEmitterState s = Make(d);
    StepEmitter(&s, d, p);  // born
    for (u32 i = 0; i < 32; ++i)
    {
        StepEmitter(&s, d, p);  // half a second
    }
    const ParticleLook look = EvaluateLook(d, s.buffer, s.buffer.Slot(0));
    CHECK(look.size == 1.0f);
    CHECK(look.colour.r == 0.5f);
    CHECK(look.colour.g == 0.5f);
    CHECK(look.colour.b == 0.25f);
    CHECK(look.colour.a == 0.5f);
}

TEST_CASE("CpuStep: the state hash sees every bit and nothing else", "[particles][cpu][determinism]")
{
    const EmitterDesc d = FountainDesc();
    StepParams p;
    CHECK(Run(d, 100, p) == Run(d, 100, p));
    CHECK(Run(d, 100, p) != Run(d, 101, p));
    EmitterDesc other = d;
    other.seed = d.seed + 1;
    CHECK(Run(d, 100, p) != Run(other, 100, p));
    // Another capacity with room to spare gives the same live particles, so the same hash.
    other = d;
    other.capacity = 900;
    CHECK(Run(d, 100, p) == Run(other, 100, p));
    // One flipped bit of one live particle changes it.
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < 100; ++i)
    {
        StepEmitter(&s, d, p);
    }
    const u64 base = StateHash(s);
    f32& x = s.buffer.position_x[s.buffer.Slot(s.buffer.count / 2)];
    const f32 saved = x;
    x = x + 1.0e-6f * (x == 0.0f ? 1.0f : x);
    CHECK(StateHash(s) != base);
    x = saved;
    CHECK(StateHash(s) == base);
}

TEST_CASE("CpuStep: the pinned state hashes of the reference scenes", "[particles][cpu][determinism]")
{
    StepParams p;
    p.gravity = Vec3(0.0f, -9.8f, 0.0f);
    CHECK(Run(FountainDesc(), 300, p) == 0xf537145b8f3ececdull);
    CHECK(Run(DenseDesc(), 300, p) == 0x098577d177e99a4eull);
    EmitterDesc d = DenseDesc();
    d.capacity = 400;
    d.lifetime = {0.05f, 6.0f};
    d.speed_over_life = Curve::Linear(1.0f, 0.0f);
    CHECK(Run(d, 500, p) == 0x37e921de35faa773ull);
}

TEST_CASE("CpuStep: the cost of a step of 100000 particles on one thread is recorded", "[particles][cpu][bench]")
{
    EmitterDesc d;
    d.capacity = 100000;
    d.lifetime = {3000.0f, 3000.0f};
    d.spawn.rate = 1000000.0f;
    d.speed = {1.0f, 3.0f};
    d.speed_over_life = Curve::Linear(1.0f, 0.5f);
    StepParams p;
    p.gravity = Vec3(0.0f, -9.8f, 0.0f);
    CpuEmitterState s = Make(d);
    for (u32 i = 0; i < 8; ++i)
    {
        StepEmitter(&s, d, p);
    }
    REQUIRE(s.buffer.count == 100000);
    const u32 steps = 50;
    const u64 begin = os::MonotonicTimeNanos();
    for (u32 i = 0; i < steps; ++i)
    {
        StepEmitter(&s, d, p);
    }
    const u64 ns = os::MonotonicTimeNanos() - begin;
    out::Print("particle cpu step: 100000 particles, %.3f ms per step on one thread\n",
               static_cast<double>(ns) / 1.0e6 / steps);
    CHECK(s.buffer.count == 100000);
}
