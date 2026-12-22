// The particle world: handles, the throttle and the budgets, the clamps, and equal hashes at any thread count.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

namespace
{

constexpr u64 kWorldFrame = 16666667;  // one step at 60 steps a second

EmitterDesc WorldDesc(u32 seed, u32 capacity = 300, f32 rate = 200.0f)
{
    EmitterDesc d;
    d.capacity = capacity;
    d.seed = seed;
    d.lifetime = {1.0f, 2.0f};
    d.spawn.rate = rate;
    d.shape.kind = ShapeKind::Sphere;
    d.speed = {1.0f, 3.0f};
    d.spread = 0.5f;
    return d;
}

UniquePtr<jobs::Scheduler> WorldScheduler(usize n)
{
    jobs::Scheduler::Config cfg;
    cfg.participants = n;
    return MakeUnique<jobs::Scheduler>(cfg);
}

ParticleHandle MakeOne(ParticleWorld& w, const EmitterDesc& d, u8 priority = 0)
{
    EmitterOptions o;
    o.priority = priority;
    ParticleHandle h;
    REQUIRE(w.Create(d, o, &h) == Status::Ok);
    return h;
}

// 200 emitters, moved and burst between frames, hashed after every frame.
Vector<u64> WorldScene(usize threads, u32 budget = 1000000)
{
    ParticleConfig cfg;
    cfg.max_particles_cpu = budget;
    UniquePtr<jobs::Scheduler> sched = threads == 0 ? UniquePtr<jobs::Scheduler>() : WorldScheduler(threads);
    ParticleWorld w(cfg, sched.Get());
    w.SetGravity(Vec3(0.0f, -9.8f, 0.0f));
    Vector<ParticleHandle> handles;
    for (u32 i = 0; i < 200; ++i)
    {
        EmitterDesc d = WorldDesc(i, 200 + (i % 5) * 20, 100.0f + static_cast<f32>(i % 7) * 30.0f);
        d.forces[0].kind = ForceKind::Noise;
        d.forces[0].strength = 2.0f;
        d.force_count = i % 2;
        handles.Push(MakeOne(w, d, static_cast<u8>(i % 4)));
    }
    Vector<u64> hashes;
    for (u32 frame = 0; frame < 12; ++frame)
    {
        for (u32 i = 0; i < handles.Size(); ++i)
        {
            const f32 t = static_cast<f32>(frame) + static_cast<f32>(i);
            REQUIRE(w.SetTransform(handles[i], Vec3(t, 0.5f * t, 0.0f), Vec3(1.0f, 0.0f, 0.0f)) == Status::Ok);
            if ((frame + i) % 11 == 0)
            {
                REQUIRE(w.Burst(handles[i], 40) == Status::Ok);
            }
        }
        w.Update(kWorldFrame + (frame % 3) * 5000000);
        hashes.Push(w.Hash());
    }
    return hashes;
}

}  // namespace

TEST_CASE("World: handles are generational and the lowest free slot is reused", "[particles][world]")
{
    ParticleConfig cfg;
    ParticleWorld w(cfg, nullptr);
    const ParticleHandle a = MakeOne(w, WorldDesc(1));
    const ParticleHandle b = MakeOne(w, WorldDesc(2));
    const ParticleHandle c = MakeOne(w, WorldDesc(3));
    CHECK(a.index == 0);
    CHECK(b.index == 1);
    CHECK(c.index == 2);
    CHECK(w.EmitterCount() == 3);
    REQUIRE(w.Destroy(b) == Status::Ok);
    REQUIRE(w.Destroy(a) == Status::Ok);
    const ParticleHandle d = MakeOne(w, WorldDesc(4));
    CHECK(d.index == 0);  // the lowest
    CHECK(d.generation != a.generation);
    CHECK(w.Destroy(a) == Status::Stale);
    CHECK(w.Play(a) == Status::Stale);
    CHECK(w.Stop(a) == Status::Stale);
    CHECK(w.Burst(a, 1) == Status::Stale);
    CHECK(w.SetTransform(a, Vec3(0, 0, 0), Vec3(0, 0, 0)) == Status::Stale);
    CHECK(w.SetParameter(a, WorldDesc(1)) == Status::Stale);
    CHECK(w.State(a) == nullptr);
    CHECK(w.Destroy(ParticleHandle()) == Status::Stale);
    ParticleHandle far;
    far.index = 999999;
    far.generation = 1;
    CHECK(w.Destroy(far) == Status::Stale);
    CHECK(w.State(d) != nullptr);
    const ParticleHandle e = MakeOne(w, WorldDesc(5));
    CHECK(e.index == 1);
    CHECK(w.EmitterCount() == 3);
}

TEST_CASE("World: the hash is equal at 1, 2, 4 and 16 threads for 200 emitters", "[particles][world][determinism]")
{
    const Vector<u64> one = WorldScene(1);
    REQUIRE(one.Size() == 12);
    CHECK(one[0] != one[11]);
    const usize counts[3] = {2, 4, 16};
    for (usize n : counts)
    {
        const Vector<u64> other = WorldScene(n);
        REQUIRE(other.Size() == one.Size());
        for (u32 i = 0; i < one.Size(); ++i)
        {
            CHECK(other[i] == one[i]);
        }
    }
    // Without a scheduler the answer is the same.
    const Vector<u64> serial = WorldScene(0);
    for (u32 i = 0; i < one.Size(); ++i)
    {
        CHECK(serial[i] == one[i]);
    }
    // And with the throttle engaged (a budget the live particles exceed), at every thread count.
    const Vector<u64> tight = WorldScene(1, 15000);
    CHECK(tight[11] != one[11]);
    for (usize n : {static_cast<usize>(0), static_cast<usize>(2), static_cast<usize>(4), static_cast<usize>(16)})
    {
        const Vector<u64> other = WorldScene(n, 15000);
        for (u32 i = 0; i < tight.Size(); ++i)
        {
            CHECK(other[i] == tight[i]);
        }
    }
}

TEST_CASE("World: the budgets refuse before allocating", "[particles][world][budget]")
{
    ParticleConfig cfg;
    ParticleWorld w(cfg, nullptr);
    EmitterDesc big = WorldDesc(1, 1000000);
    ParticleHandle h;
    // Ten thousand emitters of a million particles each: every one is refused, none allocates.
    for (u32 i = 0; i < 10000; ++i)
    {
        REQUIRE(w.Create(big, EmitterOptions(), &h) == Status::Budget);
        REQUIRE(!h.IsValid());
    }
    CHECK(w.EmitterCount() == 0);
    // With the per-emitter limit lifted the total still bounds the world.
    cfg.max_per_emitter = 1000000;
    cfg.max_particles_cpu = 100000;
    ParticleWorld v(cfg, nullptr);
    u32 made = 0;
    Status last = Status::Ok;
    for (u32 i = 0; i < 10000 && last == Status::Ok; ++i)
    {
        last = v.Create(big, EmitterOptions(), &h);
        made += last == Status::Ok ? 1 : 0;
    }
    CHECK(last == Status::Budget);
    CHECK(made == 0);  // a million is above 4 x 100,000
    EmitterDesc mid = WorldDesc(1, 100000);
    made = 0;
    last = Status::Ok;
    ParticleHandle first;
    for (u32 i = 0; i < 10 && last == Status::Ok; ++i)
    {
        last = v.Create(mid, EmitterOptions(), &h);
        if (last == Status::Ok && made++ == 0)
        {
            first = h;
        }
    }
    CHECK(made == 4);
    CHECK(last == Status::Budget);
    // A destroyed emitter frees its share.
    REQUIRE(v.Destroy(first) == Status::Ok);
    CHECK(v.Create(mid, EmitterOptions(), &h) == Status::Ok);
    // A bad description is InvalidParam, not Budget.
    EmitterDesc bad = WorldDesc(1);
    bad.lifetime = {-1.0f, 1.0f};
    CHECK(v.Create(bad, EmitterOptions(), &h) == Status::InvalidParam);
    EmitterOptions o;
    o.position = Vec3(Limits<f32>::QuietNaN(), 0, 0);
    CHECK(v.Create(WorldDesc(1, 10), o, &h) == Status::InvalidParam);
}

TEST_CASE("World: over budget the lowest priority is throttled first and the drops are counted",
          "[particles][world][budget]")
{
    ParticleConfig cfg;
    cfg.max_particles_cpu = 100;
    ParticleWorld w(cfg, nullptr);
    EmitterDesc d = WorldDesc(1, 130, 0.0f);
    d.lifetime = {50.0f, 50.0f};
    d.shape.kind = ShapeKind::Point;
    d.speed = {0.0f, 0.0f};
    d.spread = 0.0f;
    const ParticleHandle a = MakeOne(w, d, 5);
    const ParticleHandle b = MakeOne(w, d, 1);
    const ParticleHandle c = MakeOne(w, d, 9);
    for (const ParticleHandle h : {a, b, c})
    {
        REQUIRE(w.Burst(h, 80) == Status::Ok);
    }
    w.Update(kWorldFrame);  // nothing is live yet: nothing is throttled
    CHECK(w.LiveParticles() == 240);
    for (const ParticleHandle h : {a, b, c})
    {
        REQUIRE(w.Burst(h, 50) == Status::Ok);
    }
    w.Update(kWorldFrame);
    // Order of keeping: c (80), then a (160 > 100): a and b are throttled.
    CHECK(w.State(c)->buffer.count == 130);
    CHECK(w.State(a)->buffer.count == 80);
    CHECK(w.State(b)->buffer.count == 80);
    CHECK(w.State(c)->stats.throttled == 0);
    CHECK(w.State(a)->stats.throttled == 50);
    CHECK(w.State(b)->stats.throttled == 50);
    CHECK(w.Stats().throttled == 100);
    // The same priority: the older emitter is kept.
    ParticleWorld v(cfg, nullptr);
    const ParticleHandle x = MakeOne(v, d, 3);
    const ParticleHandle y = MakeOne(v, d, 3);
    REQUIRE(v.Burst(x, 80) == Status::Ok);
    REQUIRE(v.Burst(y, 80) == Status::Ok);
    v.Update(kWorldFrame);
    REQUIRE(v.Burst(x, 10) == Status::Ok);
    REQUIRE(v.Burst(y, 10) == Status::Ok);
    v.Update(kWorldFrame);
    CHECK(v.State(x)->buffer.count == 90);
    CHECK(v.State(y)->buffer.count == 80);
}

TEST_CASE("World: stop, play, burst, quality and the clamps", "[particles][world]")
{
    ParticleConfig cfg;
    ParticleWorld w(cfg, nullptr);
    EmitterDesc d = WorldDesc(1, 5000, 600.0f);
    const ParticleHandle h = MakeOne(w, d);
    w.Update(kWorldFrame * 6);  // 4 steps are run (the cap), 2 dropped
    CHECK(w.Stats().skipped_steps == 2);
    const u64 live = w.State(h)->buffer.count;
    CHECK(live > 0);
    REQUIRE(w.Stop(h) == Status::Ok);
    w.Update(kWorldFrame * 2);
    CHECK(w.State(h)->stats.spawned == live);  // nothing new
    REQUIRE(w.Burst(h, 25) == Status::Ok);
    w.Update(kWorldFrame);
    CHECK(w.State(h)->stats.spawned == live + 25);  // a stopped emitter still bursts on request
    REQUIRE(w.Play(h) == Status::Ok);
    w.Update(kWorldFrame);
    CHECK(w.State(h)->stats.spawned > live + 25);
    CHECK(w.Burst(h, kMaxEmitterParticles + 1) == Status::InvalidParam);
    CHECK(w.SetTransform(h, Vec3(Limits<f32>::QuietNaN(), 0, 0), Vec3(0, 0, 0)) == Status::InvalidParam);

    // Low quality halves the rate.
    ParticleConfig low = cfg;
    low.quality = ParticleQuality::Low;
    ParticleWorld lw(low, nullptr);
    ParticleWorld mw(cfg, nullptr);
    const ParticleHandle lh = MakeOne(lw, d);
    const ParticleHandle mh = MakeOne(mw, d);
    for (u32 i = 0; i < 60; ++i)
    {
        lw.Update(kWorldFrame);
        mw.Update(kWorldFrame);
    }
    const u64 ls = lw.State(lh)->stats.spawned;
    const u64 ms = mw.State(mh)->stats.spawned;
    CHECK(ms > 500);
    CHECK(ls * 2 >= ms - 4);
    CHECK(ls * 2 <= ms + 4);

    // Disabled: nothing moves.
    ParticleConfig off = cfg;
    off.enabled = false;
    ParticleWorld ow(off, nullptr);
    const ParticleHandle oh = MakeOne(ow, d);
    ow.Update(kWorldFrame * 3);
    CHECK(ow.State(oh)->buffer.count == 0);
}

TEST_CASE("World: a stopped one-shot is fired again by Restart", "[particles][world]")
{
    ParticleConfig cfg;
    ParticleWorld w(cfg, nullptr);
    EmitterDesc d = WorldDesc(1, 500, 0.0f);
    d.spawn.looping = false;
    d.spawn.duration = 0.5f;
    d.spawn.bursts[0].count = 20;
    d.spawn.burst_count = 1;
    const ParticleHandle h = MakeOne(w, d);
    w.Update(kWorldFrame);
    CHECK(w.State(h)->stats.spawned == 20);
    for (u32 i = 0; i < 90; ++i)
    {
        w.Update(kWorldFrame);
    }
    REQUIRE(w.Stop(h) == Status::Ok);
    REQUIRE(w.Play(h) == Status::Ok);
    w.Update(kWorldFrame);
    CHECK(w.State(h)->stats.spawned == 20);  // the one-shot is over
    REQUIRE(w.Restart(h) == Status::Ok);
    w.Update(kWorldFrame);
    CHECK(w.State(h)->stats.spawned == 40);
    CHECK(w.Restart(ParticleHandle()) == Status::Stale);
}

TEST_CASE("World: SetParameter validates again and keeps the particles", "[particles][world]")
{
    ParticleConfig cfg;
    ParticleWorld w(cfg, nullptr);
    const ParticleHandle h = MakeOne(w, WorldDesc(1));
    w.Update(kWorldFrame * 3);
    const u32 before = w.State(h)->buffer.count;
    EmitterDesc bad = WorldDesc(1);
    bad.spread = Limits<f32>::QuietNaN();
    CHECK(w.SetParameter(h, bad) == Status::InvalidParam);
    CHECK(w.SetParameter(h, WorldDesc(1, 301)) == Status::InvalidParam);  // another capacity
    EmitterDesc ok = WorldDesc(1);
    ok.spawn.rate = 0.0f;
    REQUIRE(w.SetParameter(h, ok) == Status::Ok);
    CHECK(w.State(h)->buffer.count == before);
    w.Update(kWorldFrame * 3);
    CHECK(w.State(h)->buffer.count == before);  // nothing new is born, nothing has died yet
    // Collision switched on after the fact gets its arrays.
    AnalyticCollision floor;
    REQUIRE(floor.AddPlane(Vec3(0, 1, 0), 100.0f) == Status::Ok);
    w.SetCollision(&floor, nullptr);
    ok.collision.mode = CollisionMode::Planes;
    ok.collision.response = CollisionResponse::Kill;
    REQUIRE(w.SetParameter(h, ok) == Status::Ok);
    w.Update(kWorldFrame);
    CHECK(w.Stats().collisions > 0);
}

TEST_CASE("World: a seeded stress of creating, playing and destroying", "[particles][world][stress]")
{
    ParticleConfig cfg;
    cfg.max_particles_cpu = 50000;
    UniquePtr<jobs::Scheduler> sched = WorldScheduler(4);
    ParticleWorld w(cfg, sched.Get());
    u64 rng = 0x9e3779b97f4a7c15ull;
    auto next = [&rng](u32 n)
    {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<u32>((rng >> 33) % n);
    };
    Vector<ParticleHandle> live;
    Vector<ParticleHandle> dead;
    for (u32 op = 0; op < 1000; ++op)
    {
        const u32 kind = next(10);
        if (kind < 4 || live.Size() == 0)
        {
            ParticleHandle h;
            EmitterOptions o;
            o.priority = static_cast<u8>(next(4));
            const Status s = w.Create(WorldDesc(next(1000), 20 + next(300), static_cast<f32>(next(500))), o, &h);
            if (s == Status::Ok)
            {
                live.Push(h);
            }
            else
            {
                CHECK(s == Status::Budget);
            }
        }
        else if (kind < 6)
        {
            const u32 i = next(static_cast<u32>(live.Size()));
            REQUIRE(w.Destroy(live[i]) == Status::Ok);
            dead.Push(live[i]);
            live[i] = live[live.Size() - 1];
            live.Pop();
        }
        else if (kind < 7)
        {
            REQUIRE(w.Burst(live[next(static_cast<u32>(live.Size()))], next(100)) == Status::Ok);
        }
        else if (kind < 8)
        {
            const ParticleHandle h = live[next(static_cast<u32>(live.Size()))];
            REQUIRE((next(2) == 0 ? w.Stop(h) : w.Play(h)) == Status::Ok);
        }
        else
        {
            w.Update(kWorldFrame);
        }
        if (dead.Size() > 0)
        {
            // A destroyed handle is stale, even after its slot was reused.
            const ParticleHandle h = dead[next(static_cast<u32>(dead.Size()))];
            REQUIRE(w.Play(h) == Status::Stale);
        }
        REQUIRE(w.EmitterCount() == live.Size());
    }
}

namespace
{

// A backend that keeps no particles: it records what the world asks of it.
class FakeBackend final : public ParticleGpuBackend
{
public:
    SimulatorReason supports = SimulatorReason::None;
    bool create_fails = false;
    bool alive = true;
    bool replay = false;
    u32 created = 0;
    u32 destroyed = 0;
    u32 restarts = 0;
    u32 next_index = 0;
    Vector<GpuStepRequest> steps;  // since the last Restart

    u32 updates = 0;
    const AnalyticCollision* set = nullptr;  // the newest given

    SimulatorReason Supports(const EmitterDesc&, const AnalyticCollision*) const override { return supports; }
    bool Update(u32, const EmitterDesc&, const AnalyticCollision* planes) override
    {
        ++updates;
        set = planes;
        return true;
    }
    bool Create(u32, const EmitterDesc&, const ParticleConfig&, const AnalyticCollision*) override
    {
        created += create_fails ? 0 : 1;
        return !create_fails;
    }
    void Destroy(u32) override { ++destroyed; }
    void Restart(u32, u32 next) override
    {
        ++restarts;
        next_index = next;
        steps.Clear();
    }
    u32 Step(u32, const GpuStepRequest& request) override
    {
        steps.Push(request);
        return request.spawn;
    }
    u32 WindowCount(u32) const override { return 0; }
    bool Alive(u32) const override { return alive; }
    bool TakeReplayRequest(u32) override
    {
        const bool was = replay;
        replay = false;
        return was;
    }
};

EmitterDesc Switching()
{
    EmitterDesc d = WorldDesc(7, 600, 180.0f);
    d.forces[0].kind = ForceKind::Noise;
    d.forces[0].strength = 2.0f;
    d.force_count = 1;
    return d;
}

void Move(ParticleWorld& w, ParticleHandle h, u32 frame)
{
    const f32 t = static_cast<f32>(frame);
    REQUIRE(w.SetTransform(h, Vec3(t * 0.1f, 0.0f, 0.0f), Vec3(6.0f, 0.0f, 0.0f)) == Status::Ok);
    w.Update(kWorldFrame);
}

}  // namespace

TEST_CASE("Simulator: the choice and its reasons", "[particles][simulator]")
{
    FakeBackend backend;
    ParticleConfig cfg;
    EmitterDesc d = Switching();
    ParticleWorld plain(cfg, nullptr);
    CHECK(plain.Reason(MakeOne(plain, d)) == SimulatorReason::NoBackend);

    ParticleWorld w(cfg, nullptr);
    w.SetGpuBackend(&backend);
    const ParticleHandle gpu = MakeOne(w, d);
    CHECK(w.Simulator(gpu) == SimulatorKind::Gpu);
    CHECK(w.Reason(gpu) == SimulatorReason::None);

    d.collision.mode = CollisionMode::World;
    CHECK(w.Reason(MakeOne(w, d)) == SimulatorReason::WorldCollision);
    d.collision.mode = CollisionMode::Off;
    backend.supports = SimulatorReason::TooManySolids;
    CHECK(w.Reason(MakeOne(w, d)) == SimulatorReason::TooManySolids);
    backend.supports = SimulatorReason::None;
    backend.create_fails = true;
    const ParticleHandle refused = MakeOne(w, d);
    CHECK(w.Reason(refused) == SimulatorReason::AllocationFailed);
    CHECK(w.Simulator(refused) == SimulatorKind::Cpu);
    CHECK(w.Stats().gpu_emitters == 1);
    CHECK(w.Stats().cpu_emitters == 3);

    cfg.simulation = SimulationChoice::Cpu;
    ParticleWorld forced(cfg, nullptr);
    forced.SetGpuBackend(&backend);
    CHECK(forced.Reason(MakeOne(forced, Switching())) == SimulatorReason::Setting);
}

TEST_CASE("Simulator: switching to the GPU and back keeps the particles to the bit", "[particles][simulator]")
{
    const EmitterDesc d = Switching();
    ParticleConfig cfg;
    ParticleWorld reference(cfg, nullptr);
    reference.SetGravity(Vec3(0.0f, -9.8f, 0.0f));
    const ParticleHandle r = MakeOne(reference, d);

    FakeBackend backend;
    cfg.simulation = SimulationChoice::Cpu;
    ParticleWorld w(cfg, nullptr);
    w.SetGpuBackend(&backend);
    w.SetGravity(Vec3(0.0f, -9.8f, 0.0f));
    const ParticleHandle h = MakeOne(w, d);
    for (u32 frame = 0; frame < 200; ++frame)
    {
        if (frame == 70)
        {
            cfg.simulation = SimulationChoice::Gpu;
            w.ApplyConfig(cfg);
            REQUIRE(w.Simulator(h) == SimulatorKind::Gpu);
            REQUIRE(backend.steps.Size() == 70);  // the whole history, shorter than the longest lifetime
            CHECK(backend.next_index == 0);
        }
        if (frame == 150)
        {
            cfg.simulation = SimulationChoice::Cpu;
            w.ApplyConfig(cfg);
            REQUIRE(w.Simulator(h) == SimulatorKind::Cpu);
            CHECK(backend.destroyed == 1);
        }
        Move(w, h, frame);
        Move(reference, r, frame);
    }
    // The CPU rebuilt the particles from the history: every one the reference holds, with its values.
    const ParticleBuffer& a = reference.State(r)->buffer;
    const ParticleBuffer& b = w.State(h)->buffer;
    REQUIRE(a.count > 100);
    u32 wrong = 0;
    u32 found = 0;
    for (u32 i = 0; i < b.count; ++i)
    {
        const u32 s = b.Slot(i);
        for (u32 j = 0; j < a.count; ++j)
        {
            const u32 t = a.Slot(j);
            if (a.spawn_index[t] == b.spawn_index[s])
            {
                ++found;
                wrong += (a.position_x[t] != b.position_x[s] || a.position_y[t] != b.position_y[s] ||
                          a.velocity_y[t] != b.velocity_y[s] || a.age[t] != b.age[s])
                             ? 1
                             : 0;
                break;
            }
        }
    }
    CHECK(wrong == 0);
    CHECK(found == b.count);
    u32 alive_a = 0;
    u32 alive_b = 0;
    for (u32 i = 0; i < a.count; ++i)
    {
        alive_a += (a.flags[a.Slot(i)] & kParticleDead) == 0 ? 1 : 0;
    }
    for (u32 i = 0; i < b.count; ++i)
    {
        alive_b += (b.flags[b.Slot(i)] & kParticleDead) == 0 ? 1 : 0;
    }
    CHECK(alive_a == alive_b);
    CHECK(reference.State(r)->next_index == w.State(h)->next_index);
    CHECK(reference.State(r)->stats.spawned == w.State(h)->stats.spawned);
}

TEST_CASE("Simulator: a lost ring is replayed, a dead one moves to the CPU", "[particles][simulator]")
{
    FakeBackend backend;
    ParticleConfig cfg;
    ParticleWorld w(cfg, nullptr);
    w.SetGpuBackend(&backend);
    const ParticleHandle h = MakeOne(w, Switching());
    for (u32 frame = 0; frame < 30; ++frame)
    {
        Move(w, h, frame);
    }
    const u32 next = w.State(h)->next_index;
    backend.replay = true;
    const u32 restarts = backend.restarts;
    Move(w, h, 30);
    CHECK(backend.restarts == restarts + 1);
    CHECK(backend.steps.Size() == 31);
    u32 spawned = 0;
    for (u32 i = 0; i < 30; ++i)
    {
        spawned += backend.steps[i].spawn;
    }
    CHECK(spawned == next);

    backend.alive = false;
    Move(w, h, 31);
    CHECK(w.Simulator(h) == SimulatorKind::Cpu);
    CHECK(w.Reason(h) == SimulatorReason::AllocationFailed);
    CHECK(w.State(h)->buffer.count > 50);
    CHECK(w.State(h)->step == 32);
}

TEST_CASE("Simulator: the replay is bounded for a hostile lifetime", "[particles][simulator]")
{
    FakeBackend backend;
    ParticleConfig cfg;
    cfg.max_replay_steps = 40;
    ParticleWorld w(cfg, nullptr);
    w.SetGpuBackend(&backend);
    EmitterDesc d = Switching();
    d.lifetime = {3600.0f, 3600.0f};
    REQUIRE(d.Validate() == Status::Ok);
    const ParticleHandle h = MakeOne(w, d);
    for (u32 frame = 0; frame < 100; ++frame)
    {
        Move(w, h, frame);
    }
    backend.replay = true;
    Move(w, h, 100);
    CHECK(backend.steps.Size() == 41);  // 40 replayed and this frame's
    CHECK(backend.next_index > 0);      // the older particles are gone, the newer keep their indices
}

TEST_CASE("Simulator: a longer lifetime set at run time lengthens the history", "[particles][simulator]")
{
    FakeBackend backend;
    ParticleConfig cfg;
    ParticleWorld w(cfg, nullptr);
    w.SetGpuBackend(&backend);
    EmitterDesc d = Switching();
    d.lifetime = {1.0f, 1.0f};
    const ParticleHandle h = MakeOne(w, d);
    for (u32 frame = 0; frame < 100; ++frame)
    {
        Move(w, h, frame);
    }
    d.lifetime = {3.0f, 3.0f};
    REQUIRE(w.SetParameter(h, d) == Status::Ok);
    CHECK(backend.updates == 1);    // changed where it is:
    CHECK(backend.destroyed == 0);  // no round trip through the CPU
    for (u32 frame = 100; frame < 300; ++frame)
    {
        Move(w, h, frame);
    }
    backend.replay = true;
    Move(w, h, 300);
    CHECK(backend.steps.Size() == 182 + 1);  // three seconds, not one
}

TEST_CASE("Simulator: the world's collision set reaches the GPU, and solids added later do", "[particles][simulator]")
{
    FakeBackend backend;
    ParticleConfig cfg;
    AnalyticCollision floor;
    ParticleWorld w(cfg, nullptr);
    w.SetGpuBackend(&backend);
    EmitterDesc d = Switching();
    d.collision.mode = CollisionMode::Planes;
    REQUIRE(d.Validate() == Status::Ok);
    const ParticleHandle h = MakeOne(w, d);
    w.SetCollision(&floor, nullptr);
    CHECK(backend.set == &floor);
    const u32 before = backend.updates;
    w.Update(kWorldFrame);
    CHECK(backend.updates == before);  // nothing changed
    REQUIRE(floor.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f) == Status::Ok);
    w.Update(kWorldFrame);
    CHECK(backend.updates == before + 1);
    CHECK(w.Simulator(h) == SimulatorKind::Gpu);
}

TEST_CASE("Simulator: capacity held on the GPU does not count against the CPU's budget", "[particles][simulator]")
{
    FakeBackend backend;
    ParticleConfig cfg;
    cfg.max_particles_cpu = 1000;
    cfg.max_particles = 1000000;
    ParticleWorld w(cfg, nullptr);
    w.SetGpuBackend(&backend);
    EmitterDesc d = Switching();
    d.capacity = 2000;
    for (u32 i = 0; i < 40; ++i)
    {
        MakeOne(w, d);
    }
    d.collision.mode = CollisionMode::World;  // stays on the CPU
    CHECK(w.Reason(MakeOne(w, d)) == SimulatorReason::WorldCollision);
}

TEST_CASE("Particle world: a one-shot that ends during a catch-up still reports that it finished", "[particles]")
{
    ParticleWorld w(ParticleConfig(), nullptr);
    EmitterDesc d;
    d.capacity = 16;
    d.lifetime = {0.1f, 0.1f};
    d.spawn.looping = false;
    d.spawn.duration = 0.1f;
    d.spawn.rate = 60.0f;
    const ParticleHandle h = MakeOne(w, d);
    REQUIRE(w.SetEvents(h, ParticleEventBit(ParticleEventKind::Finished) |
                               ParticleEventBit(ParticleEventKind::Birth)) == Status::Ok);
    REQUIRE(w.CatchUp(h, 1000000000ull) == Status::Ok);
    w.Update(16666667);
    w.Update(16666667);  // events arrive one update later
    u32 finished = 0;
    u32 other = 0;
    for (const ParticleEvent& event : w.Events())
    {
        finished += event.event.kind == ParticleEventKind::Finished ? 1 : 0;
        other += event.event.kind == ParticleEventKind::Finished ? 0 : 1;
    }
    CHECK(finished == 1);
    CHECK(other == 0);  // what else happened in the time made up is not news
}
