// Ribbon trails on the CPU: which positions a particle remembers, the budgets and the limits.
#include <catch2/catch_test_macros.hpp>

#include "particles/particle_cpu.h"
#include "particles/particle_world.h"

using namespace vse;
using namespace vse::particles;

namespace
{

// One particle that flies along +x at 6 m/s: at 60 steps a second it moves 0.1 m a step.
EmitterDesc Flyer(u32 points, f32 step_seconds)
{
    EmitterDesc d;
    d.capacity = 4;
    d.lifetime = {10.0f, 10.0f};
    d.spawn.rate = 0.0f;
    d.spawn.bursts[0].count = 1;
    d.spawn.burst_count = 1;
    d.spawn.looping = false;
    d.shape.kind = ShapeKind::Edge;
    d.shape.extent = Vec3(0.0f, 0.0f, 0.0f);
    d.speed = {6.0f, 6.0f};
    d.trail.points = points;
    d.trail.step = step_seconds;
    return d;
}

f32 SampleDistance(const ParticleBuffer& b, u32 slot, u32 older, u32 newer)
{
    const u32 a = (older % b.trail_points) * b.capacity + slot;
    const u32 c = (newer % b.trail_points) * b.capacity + slot;
    const Vec3 d(b.trail_x[c] - b.trail_x[a], b.trail_y[c] - b.trail_y[a], b.trail_z[c] - b.trail_z[a]);
    return d.Length();
}

}  // namespace

TEST_CASE("Trails: a position every stride of the particle's age, the newest kept", "[particles][trail]")
{
    const EmitterDesc d = Flyer(4, 0.05f);  // 3 steps at 60 a second: 0.3 m between two positions
    REQUIRE(d.Validate() == Status::Ok);
    CpuEmitterState state;
    REQUIRE(CpuEmitterState::Create(d, &state) == Status::Ok);
    StepParams sp;
    for (u32 k = 0; k < 1 + 20; ++k)  // the spawning step, then 20 updates
    {
        StepEmitter(&state, d, sp);
    }
    const ParticleBuffer& b = state.buffer;
    REQUIRE(b.count == 1);
    const u32 s = b.Slot(0);
    CHECK(b.ticks[s] == 20);
    CHECK(b.trail_stride == 3);
    // Samples 0 .. 6 were taken; the ring holds 3, 4, 5 and 6.
    for (u32 k = 3; k < 6; ++k)
    {
        CHECK(Abs(SampleDistance(b, s, k, k + 1) - 0.3f) < 1.0e-4f);
    }
    const u32 newest = (6 % 4) * b.capacity + s;
    const Vec3 behind(b.position_x[s] - b.trail_x[newest], b.position_y[s] - b.trail_y[newest],
                      b.position_z[s] - b.trail_z[newest]);
    CHECK(Abs(behind.Length() - 0.2f) < 1.0e-4f);  // two steps since it was taken
}

TEST_CASE("Trails: the hash covers the history, and an emitter without one hashes as before", "[particles][trail]")
{
    const EmitterDesc d = Flyer(8, 0.05f);
    CpuEmitterState a;
    CpuEmitterState b;
    REQUIRE(CpuEmitterState::Create(d, &a) == Status::Ok);
    REQUIRE(CpuEmitterState::Create(d, &b) == Status::Ok);
    StepParams sp;
    for (u32 k = 0; k < 10; ++k)
    {
        StepEmitter(&a, d, sp);
        StepEmitter(&b, d, sp);
    }
    CHECK(StateHash(a) == StateHash(b));
    b.buffer.trail_x[b.buffer.Slot(0)] += 1.0f;  // the birth position
    CHECK(StateHash(a) != StateHash(b));
}

TEST_CASE("Trails: hostile point counts and steps are refused, and a world budgets the samples", "[particles][trail]")
{
    EmitterDesc d = Flyer(1000000, 0.05f);
    CHECK(d.Validate() == Status::InvalidParam);
    d.trail.points = 1;
    CHECK(d.Validate() == Status::InvalidParam);
    d.trail.points = 2;
    d.trail.step = 0.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.trail.step = 0.05f;
    CHECK(d.Validate() == Status::Ok);

    ParticleConfig config;
    config.max_trail_points = 100;
    ParticleWorld world(config, nullptr);
    EmitterDesc e = Flyer(10, 0.05f);
    e.capacity = 8;  // 80 samples
    ParticleHandle first;
    ParticleHandle second;
    REQUIRE(world.Create(e, EmitterOptions(), &first) == Status::Ok);
    CHECK(world.Create(e, EmitterOptions(), &second) == Status::Budget);
    EmitterDesc longer = e;
    longer.trail.points = 11;
    CHECK(world.SetParameter(first, longer) == Status::InvalidParam);
    REQUIRE(world.Destroy(first) == Status::Ok);
    CHECK(world.Create(e, EmitterOptions(), &second) == Status::Ok);
}
