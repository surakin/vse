// Sub-emitters and events on the CPU simulator.

#include "jobs/scheduler.h"
#include "particles/particles.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;
using namespace vse::particles;

namespace
{

// A fountain whose drops splash on the ground.
EmitterDesc Fountain()
{
    EmitterDesc d;
    d.capacity = 500;
    d.spawn.rate = 100.0f;
    d.lifetime = {5.0f, 5.0f};
    d.speed = {0.0f, 0.0f};
    d.collision.mode = CollisionMode::Planes;
    d.collision.response = CollisionResponse::Kill;
    return d;
}

EmitterDesc Splash()
{
    EmitterDesc d;
    d.capacity = 4000;
    d.spawn.rate = 0.0f;
    d.lifetime = {10.0f, 10.0f};
    d.speed = {1.0f, 2.0f};
    return d;
}

SubEmitterLink OnHit(u32 count)
{
    SubEmitterLink link;
    link.kind = ParticleEventKind::Collision;
    link.count = count;
    return link;
}

struct Fall
{
    ParticleWorld world;
    AnalyticCollision ground;
    ParticleHandle drops;
    ParticleHandle splash;

    explicit Fall(jobs::Scheduler* scheduler, f32 probability = 1.0f) : world(ParticleConfig(), scheduler)
    {
        ground.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f);
        world.SetCollision(&ground, nullptr);
        world.SetGravity(Vec3(0.0f, -9.8f, 0.0f));
        EmitterOptions options;
        options.position = Vec3(0.0f, 1.0f, 0.0f);
        REQUIRE(world.Create(Fountain(), options, &drops) == Status::Ok);
        REQUIRE(world.Create(Splash(), EmitterOptions(), &splash) == Status::Ok);
        SubEmitterLink link = OnHit(3);
        link.probability = probability;
        REQUIRE(world.Link(drops, link, splash) == Status::Ok);
    }
    void Run(u32 frames)
    {
        for (u32 i = 0; i < frames; ++i)
        {
            world.Update(1000000000ull / 60);
        }
    }
};

}  // namespace

TEST_CASE("Sub-emitters: every landing splashes, the same at any thread count", "[particles][sub_emitter]")
{
    u64 hashes[3] = {};
    const u32 threads[3] = {0, 2, 8};
    for (u32 i = 0; i < 3; ++i)
    {
        jobs::Scheduler::Config cfg;
        cfg.participants = threads[i] == 0 ? 1 : threads[i];
        jobs::Scheduler scheduler(cfg);
        Fall fall(threads[i] == 0 ? nullptr : &scheduler);
        fall.Run(120);
        const u64 landed = fall.world.State(fall.drops)->stats.collisions;
        CHECK(landed > 100);
        CHECK(fall.world.State(fall.splash)->stats.spawned == 3 * landed);
        hashes[i] = fall.world.Hash();
    }
    CHECK(hashes[0] == hashes[1]);
    CHECK(hashes[0] == hashes[2]);

    Fall half(nullptr, 0.5f);
    half.Run(120);
    const u64 asked = 3 * half.world.State(half.drops)->stats.collisions;
    const u64 born = half.world.State(half.splash)->stats.spawned;
    CHECK(born > asked * 4 / 10);
    CHECK(born < asked * 6 / 10);
}

TEST_CASE("Sub-emitters: links that would cycle, run too deep or name a scheduled child are refused",
          "[particles][sub_emitter]")
{
    ParticleWorld world(ParticleConfig(), nullptr);
    ParticleHandle h[4];
    for (ParticleHandle& handle : h)
    {
        REQUIRE(world.Create(Splash(), EmitterOptions(), &handle) == Status::Ok);
    }
    const SubEmitterLink link = OnHit(1);
    CHECK(world.Link(h[0], link, h[0]) == Status::InvalidParam);
    REQUIRE(world.Link(h[1], link, h[2]) == Status::Ok);
    CHECK(world.Link(h[2], link, h[1]) == Status::InvalidParam);  // a cycle
    CHECK(world.Link(h[3], link, h[2]) == Status::InvalidParam);  // a second parent
    REQUIRE(world.Link(h[0], link, h[1]) == Status::Ok);          // three in the chain
    CHECK(world.Link(h[2], link, h[3]) == Status::InvalidParam);  // four
    ParticleHandle busy;
    REQUIRE(world.Create(Fountain(), EmitterOptions(), &busy) == Status::Ok);
    CHECK(world.Link(h[3], link, busy) == Status::InvalidParam);
    CHECK(world.Link(h[0], link, ParticleHandle()) == Status::Stale);
    // Destroying the middle frees both ends.
    REQUIRE(world.Destroy(h[1]) == Status::Ok);
    CHECK(world.Link(h[3], link, h[2]) == Status::Ok);
}

TEST_CASE("Particle events: what was asked for arrives one update later, in emitter order", "[particles][events]")
{
    ParticleWorld world(ParticleConfig(), nullptr);
    EmitterDesc d;
    d.capacity = 8;
    d.spawn.rate = 0.0f;
    d.spawn.looping = false;
    d.spawn.duration = 0.05f;
    d.lifetime = {0.1f, 0.1f};
    ParticleHandle first;
    ParticleHandle second;
    REQUIRE(world.Create(d, EmitterOptions(), &first) == Status::Ok);
    REQUIRE(world.Create(d, EmitterOptions(), &second) == Status::Ok);
    REQUIRE(world.SetEvents(first, kAllParticleEvents) == Status::Ok);
    REQUIRE(world.SetEvents(second, ParticleEventBit(ParticleEventKind::Birth)) == Status::Ok);
    CHECK(world.Reason(first) != SimulatorReason::None);
    CHECK(world.SetEvents(first, 0x80) == Status::InvalidParam);
    REQUIRE(world.Burst(second, 1) == Status::Ok);
    REQUIRE(world.Burst(first, 2) == Status::Ok);
    const u64 frame = 1000000000ull / 60 + 1;
    world.Update(frame);
    CHECK(world.Events().Size() == 0);  // not yet
    world.Update(frame);
    REQUIRE(world.Events().Size() == 3);
    CHECK(world.Events()[0].emitter == first);
    CHECK(world.Events()[0].event.kind == ParticleEventKind::Birth);
    CHECK(world.Events()[1].emitter == first);
    CHECK(world.Events()[2].emitter == second);
    u32 deaths = 0;
    u32 finished = 0;
    for (u32 i = 0; i < 20; ++i)
    {
        world.Update(frame);
        for (const ParticleEvent& e : world.Events())
        {
            deaths += e.event.kind == ParticleEventKind::Death ? 1 : 0;
            finished += e.event.kind == ParticleEventKind::Finished ? 1 : 0;
        }
    }
    CHECK(deaths == 2);
    CHECK(finished == 1);
    CHECK(world.DroppedEvents() == 0);
}

TEST_CASE("Sub-emitters: a child has no catch-up or burst of its own", "[particles][sub_emitter]")
{
    Fall fall(nullptr);
    fall.Run(60);
    const u64 step = fall.world.State(fall.splash)->step;
    REQUIRE(fall.world.CatchUp(fall.splash, 1000000000ull) == Status::Ok);
    CHECK(fall.world.State(fall.splash)->step == step);
    CHECK(fall.world.Burst(fall.splash, 5) == Status::InvalidParam);
    // Without its parent it steps on from where it was.
    REQUIRE(fall.world.Destroy(fall.drops) == Status::Ok);
    fall.Run(6);
    CHECK(fall.world.State(fall.splash)->step >= step + 4);
}

TEST_CASE("Particle events: past the limit the oldest go, and are counted", "[particles][events]")
{
    ParticleWorld world(ParticleConfig(), nullptr);
    EmitterDesc d;
    d.capacity = 20000;
    d.spawn.rate = 0.0f;
    d.lifetime = {1.0f, 1.0f};
    ParticleHandle h;
    REQUIRE(world.Create(d, EmitterOptions(), &h) == Status::Ok);
    REQUIRE(world.SetEvents(h, ParticleEventBit(ParticleEventKind::Birth)) == Status::Ok);
    REQUIRE(world.Burst(h, 10000) == Status::Ok);
    const u64 frame = 1000000000ull / 60 + 1;
    world.Update(frame);
    world.Update(frame);
    REQUIRE(world.Events().Size() == kMaxWorldEvents);
    CHECK(world.DroppedEvents() == 10000 - kMaxWorldEvents);
    CHECK(world.Events()[kMaxWorldEvents - 1].event.spawn_index == 9999);
}

namespace
{

// A backend that takes every emitter but those of 777 particles.
struct Picky final : ParticleGpuBackend
{
    u32 live = 0;
    SimulatorReason Supports(const EmitterDesc&, const AnalyticCollision*) const override
    {
        return SimulatorReason::None;
    }
    bool Create(u32, const EmitterDesc& desc, const ParticleConfig&, const AnalyticCollision*) override
    {
        live += desc.capacity != 777 ? 1 : 0;
        return desc.capacity != 777;
    }
    bool Update(u32, const EmitterDesc&, const AnalyticCollision*) override { return true; }
    void Destroy(u32) override { --live; }
    void Restart(u32, u32) override {}
    u32 Step(u32, const GpuStepRequest& request) override { return request.spawn; }
    u32 WindowCount(u32) const override { return 0; }
    bool Alive(u32) const override { return true; }
    bool TakeReplayRequest(u32) override { return false; }
    bool SetLinks(u32, Span<const GpuSubEmitter>, bool) override { return true; }
};

}  // namespace

TEST_CASE("Sub-emitters: a group the GPU takes only in part runs on the CPU", "[particles][sub_emitter]")
{
    for (u32 refused = 0; refused < 2; ++refused)
    {
        Picky backend;
        ParticleWorld world(ParticleConfig(), nullptr);
        world.SetGpuBackend(&backend);
        EmitterDesc parent = Splash();
        EmitterDesc child = Splash();
        (refused == 0 ? parent : child).capacity = 777;
        ParticleHandle p;
        ParticleHandle c;
        REQUIRE(world.Create(parent, EmitterOptions(), &p) == Status::Ok);
        REQUIRE(world.Create(child, EmitterOptions(), &c) == Status::Ok);
        REQUIRE(world.Link(p, OnHit(1), c) == Status::Ok);
        CHECK(world.Simulator(p) == SimulatorKind::Cpu);
        CHECK(world.Simulator(c) == SimulatorKind::Cpu);
        CHECK(backend.live == 0);
    }
}

TEST_CASE("Sub-emitters: a child knows its parent until the parent goes", "[particles]")
{
    Fall f(nullptr);
    CHECK(f.world.Parent(f.drops) == ParticleHandle());
    CHECK(f.world.Parent(f.splash) == f.drops);
    REQUIRE(f.world.Destroy(f.drops) == Status::Ok);
    CHECK(f.world.Parent(f.splash) == ParticleHandle());
    CHECK(f.world.Parent(f.drops) == ParticleHandle());  // a stale handle
}
