// Navigation through components: agents, goals, obstacles and links made only by adding data to entities, the same
// world state at any thread count, a saved world that loads and goes on, and entities that go away while they walk.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "navigation/nav_cache.h"
#include "navigation/nav_components.h"
#include "navigation/nav_system.h"
#include "path_world.h"
#include "spatial/components.h"
#include "storage/builtin_components.h"
#include "storage/identity.h"
#include "storage/memory_store.h"
#include "storage/world_storage.h"

using namespace vse;
using namespace vse::nav;

namespace
{

constexpr f32 kNsStep = 1.0f / 30.0f;

jobs::Scheduler::Config NsSchedulerConfig(usize participants)
{
    jobs::Scheduler::Config config;
    config.participants = participants;
    config.pin = false;
    return config;
}

struct NsScene
{
    PathWorld w;
    jobs::Scheduler scheduler;
    UniquePtr<TileCache> cache;
    ecs::World world;
    storage::KeyIndex keys;
    UniquePtr<NavSystem> system;
    Vector<ecs::Entity> agents;
    ecs::Entity obstacle;
    storage::KeyGenerator generator = storage::KeyGenerator::Seeded(4242);

    explicit NsScene(usize threads, bool build = true) : scheduler(NsSchedulerConfig(threads))
    {
        w.Quad(0, 0, 40, 40, 1.0f);
        w.Bake(40.0f);
        TileCacheConfig config;
        config.rebuilds_per_frame = 64;
        cache = MakeUnique<TileCache>(&w.mesh, &w.grid, &w.set, &w.bins, w.agent, Span<const AreaVolume>(), config,
                                      &scheduler);
        NavSystemConfig sc;
        sc.fixed_step = kNsStep;
        sc.crowd.path.max_nodes = 8192;
        sc.crowd.path.search_budget = 20000;
        system = MakeUnique<NavSystem>(&w.mesh, &scheduler, sc);
        system->SetTileCache(cache.Get());
        system->SetKeyIndex(&keys);
        if (build)
        {
            Build();
        }
    }

    static NavAgent Params()
    {
        NavAgent a;
        a.radius = 0.25f;
        a.settle_radius = 1.0f;
        a.settle_time = 0.5f;
        return a;
    }

    ecs::Entity AddAgent(f32 x, f32 z, f32 gx, f32 gz)
    {
        ecs::LocalTransform t;
        t.position = Vec3d(x, 1.0, z);
        NavGoal g;
        g.point = Vec3(gx, 1.0f, gz);
        const ecs::Entity e = world.Create(t, Params(), g);
        agents.Push(e);
        REQUIRE(keys.Assign(world, e, generator.Next()).Ok());
        return e;
    }

    void Build()
    {
        for (u32 i = 0; i < 50; ++i)
        {
            const f32 fx = static_cast<f32>(i % 10);
            const f32 fz = static_cast<f32>(i / 10);
            AddAgent(2.0f + fx * 1.2f, 2.0f + fz * 1.2f, 28.0f + fx * 1.0f, 28.0f + fz * 1.0f);
        }
        ecs::LocalTransform t;
        t.position = Vec3d(18.0, 1.0, 18.0);
        NavObstacle o;
        o.radius = 2.0f;
        obstacle = world.Create(t, o);
        REQUIRE(keys.Assign(world, obstacle, generator.Next()).Ok());
    }

    void MoveObstacle(f32 x, f32 z) { world.Get<ecs::LocalTransform>(obstacle)->position = Vec3d(x, 1.0, z); }

    // Runs frames; the obstacle moves once, halfway.
    void Run(u32 frames, bool move = true)
    {
        for (u32 f = 0; f < frames; ++f)
        {
            if (move && f == frames / 2)
            {
                MoveObstacle(22.0f, 14.0f);
            }
            system->Update(world, kNsStep);
        }
    }

    u32 CountState(CrowdState s)
    {
        u32 n = 0;
        for (u32 i = 0; i < agents.Size(); ++i)
        {
            const NavAgentState* st = world.Get<NavAgentState>(agents[i]);
            n += (st != nullptr && st->state == s) ? 1 : 0;
        }
        return n;
    }
};

}  // namespace

TEST_CASE("NavSystem: components alone make fifty agents walk round a moving obstacle", "[nav][system]")
{
    NsScene s(2);
    s.Run(900);
    CHECK(s.system->AgentCount() == 50);
    CHECK(s.system->Rejected() == 0);
    CHECK(s.cache->ObstacleCount() == 1);
    CHECK(s.CountState(CrowdState::Arrived) + s.CountState(CrowdState::Blocked) >= 45);
    CHECK(s.CountState(CrowdState::Arrived) >= 40);
    // Every agent's entity moved to its goal's neighbourhood, and none is inside the obstacle (22, 14, radius 2).
    for (u32 i = 0; i < s.agents.Size(); ++i)
    {
        const ecs::LocalTransform* t = s.world.Get<ecs::LocalTransform>(s.agents[i]);
        REQUIRE(t != nullptr);
        const f32 dx = static_cast<f32>(t->position.x) - 22.0f;
        const f32 dz = static_cast<f32>(t->position.z) - 14.0f;
        CHECK(Sqrt(dx * dx + dz * dz) > 1.9f);
        CHECK(t->position.x > 20.0);
    }
    // The system gave them bounds in the gameplay set.
    CHECK(s.world.Has<spatial::SpatialBounds>(s.agents[0]));
    CHECK(s.world.Has<spatial::SpatialBounds>(s.obstacle));
}

TEST_CASE("NavSystem: the same state at 1, 2, 4 and 16 threads", "[nav][system]")
{
    u64 first = 0;
    for (const usize threads : {1u, 2u, 4u, 16u})
    {
        NsScene s(threads);
        s.Run(400);
        const u64 h = s.system->StateHash();
        if (first == 0)
        {
            first = h;
        }
        CHECK(h == first);
        CHECK(h != 0);
    }
}

TEST_CASE("NavSystem: events say who arrived", "[nav][system]")
{
    NsScene s(2, false);
    const ecs::Entity a = s.AddAgent(5, 5, 12, 5);
    u32 arrived = 0;
    for (u32 f = 0; f < 600 && arrived == 0; ++f)
    {
        s.system->Update(s.world, kNsStep);
        for (const NavEvent& ev : s.system->Events())
        {
            if (ev.kind == NavEventKind::Arrived && ev.entity == a)
            {
                ++arrived;
            }
        }
    }
    CHECK(arrived == 1);
    // A goal off the mesh is told as a failure.
    NavGoal far;
    far.point = Vec3(500, 1, 500);
    s.world.Set(a, far);
    s.system->Update(s.world, kNsStep);
    bool failed = false;
    for (const NavEvent& ev : s.system->Events())
    {
        failed = failed || (ev.kind == NavEventKind::PathFailed && ev.entity == a);
    }
    CHECK(failed);
}

TEST_CASE("NavSystem: an entity destroyed or stripped of its agent leaves the crowd", "[nav][system]")
{
    NsScene s(4);
    s.Run(60, false);
    REQUIRE(s.system->AgentCount() == 50);
    for (u32 i = 0; i < 5; ++i)
    {
        REQUIRE(s.world.Destroy(s.agents[i]) == ecs::Status::Ok);
    }
    for (u32 i = 5; i < 10; ++i)
    {
        REQUIRE(s.world.Remove<NavAgent>(s.agents[i]) == ecs::Status::Ok);
    }
    s.Run(60, false);
    CHECK(s.system->AgentCount() == 40);
    CHECK(s.system->GetCrowd().Count() == 40);
    CHECK(s.system->AgentOf(s.agents[0]) == 0);
    CHECK(s.system->AgentOf(s.agents[20]) != 0);
    // The others go on and arrive.
    s.Run(700, false);
    CHECK(s.CountState(CrowdState::Arrived) >= 30);
    // A destroyed obstacle frees its tiles.
    REQUIRE(s.world.Destroy(s.obstacle) == ecs::Status::Ok);
    s.Run(3, false);
    CHECK(s.cache->ObstacleCount() == 0);
}

TEST_CASE("NavSystem: a goal that names an entity follows it", "[nav][system]")
{
    NsScene s(2, false);
    ecs::LocalTransform t;
    t.position = Vec3d(30.0, 1.0, 30.0);
    const ecs::Entity target = s.world.Create(t);
    REQUIRE(s.keys.Sync(s.world).Ok());
    storage::KeyGenerator gen = storage::KeyGenerator::Seeded(77);
    REQUIRE(s.keys.Assign(s.world, target, gen.Next()).Ok());
    const ecs::Entity a = s.AddAgent(5, 5, 0, 0);
    NavGoal g;
    g.kind = NavGoalKind::Entity;
    g.target.key = s.keys.KeyOf(target);
    g.stop_distance = 1.5f;
    s.world.Set(a, g);
    s.Run(300, false);
    const auto dist = [&]()
    {
        const ecs::LocalTransform* me = s.world.Get<ecs::LocalTransform>(a);
        const ecs::LocalTransform* you = s.world.Get<ecs::LocalTransform>(target);
        const f64 dx = me->position.x - you->position.x;
        const f64 dz = me->position.z - you->position.z;
        return static_cast<f32>(Sqrt(static_cast<f32>(dx * dx + dz * dz)));
    };
    CHECK(dist() < 3.5f);
    // The target moves away: the agent follows.
    s.world.Get<ecs::LocalTransform>(target)->position = Vec3d(10.0, 1.0, 35.0);
    s.Run(400, false);
    CHECK(dist() < 3.5f);
}

TEST_CASE("NavSystem: a link entity joins two islands and a closed one does not", "[nav][system]")
{
    NsScene* unused = nullptr;
    (void)unused;
    PathWorld w;
    w.Quad(0, 0, 12, 12, 1.0f);
    w.Quad(20, 0, 32, 12, 1.0f);
    w.Bake(32.0f);
    jobs::Scheduler scheduler(NsSchedulerConfig(2));
    NavSystemConfig sc;
    sc.fixed_step = kNsStep;
    NavSystem nav_system(&w.mesh, &scheduler, sc);
    ecs::World world;
    NavLinkPoints link;
    link.start = Vec3(11, 1, 6);
    link.end = Vec3(21, 1, 6);
    link.radius = 1.0f;
    link.two_way = true;
    link.enabled = false;
    const ecs::Entity door = world.Create(link);
    ecs::LocalTransform t;
    t.position = Vec3d(3.0, 1.0, 6.0);
    NavGoal g;
    g.point = Vec3(28, 1, 6);
    NavAgent agent;
    agent.radius = 0.25f;
    agent.settle_radius = 1.0f;
    const ecs::Entity a = world.Create(t, agent, g);
    nav_system.Update(world, kNsStep);
    CHECK(w.mesh.OffMeshLinkCount() == 1);
    for (u32 f = 0; f < 300; ++f)
    {
        nav_system.Update(world, kNsStep);
    }
    // The door is shut: the agent waits at the near side.
    CHECK(world.Get<ecs::LocalTransform>(a)->position.x < 14.0);
    NavLinkPoints open = link;
    open.enabled = true;
    world.Set(door, open);
    nav_system.Update(world, kNsStep);
    NavGoal again = g;
    again.point = Vec3(28, 1, 6.5f);
    world.Set(a, again);
    for (u32 f = 0; f < 900; ++f)
    {
        nav_system.Update(world, kNsStep);
    }
    CHECK(world.Get<ecs::LocalTransform>(a)->position.x > 24.0);
    // Without its entity the link is gone from the mesh.
    REQUIRE(world.Destroy(door) == ecs::Status::Ok);
    nav_system.Update(world, kNsStep);
    CHECK(w.mesh.OffMeshLinkCount() == 0);
}

TEST_CASE("NavSystem: a box obstacle's half sizes lie along the entity's own axes", "[nav][system]")
{
    NsScene s(1, false);
    ecs::LocalTransform t;
    t.position = Vec3d(20.0, 1.0, 20.0);
    NavObstacle o;
    o.shape = NavObstacleShape::Box;
    o.half_extents = Vec3(5.0f, 1.0f, 0.5f);  // long east to west
    s.world.Create(t, o);
    s.system->Update(s.world, kNsStep);
    const auto walkable = [&s](f32 x, f32 z)
    {
        const Filter filter;
        PolyRef poly;
        Vec3 at;
        return s.w.mesh.FindNearestPoly(Vec3(x, 1.0f, z), Vec3(0.1f, 2.0f, 0.1f), filter, &poly, &at) == Status::Ok;
    };
    CHECK_FALSE(walkable(24.0f, 20.0f));
    CHECK_FALSE(walkable(16.0f, 20.0f));
    CHECK(walkable(20.0f, 24.0f));
    CHECK(walkable(20.0f, 16.0f));
}

TEST_CASE("NavSystem: bad components are refused, not trusted", "[nav][system]")
{
    NavAgent bad;
    bad.radius = NAN;
    CHECK(Validate(bad) == Status::InvalidParam);
    bad = NavAgent();
    bad.drive = static_cast<NavDrive>(9);
    CHECK(Validate(bad) == Status::InvalidParam);
    NavGoal goal;
    goal.stop_distance = -1.0f;
    CHECK(Validate(goal) == Status::InvalidParam);
    NavObstacle o;
    o.radius = 0.0f;
    CHECK(Validate(o) == Status::InvalidParam);
    NavLinkPoints l;
    l.radius = 0.0f;
    CHECK(Validate(l) == Status::InvalidParam);

    NsScene s(1, false);
    NavAgent nan_agent = NsScene::Params();
    nan_agent.max_speed = NAN;
    ecs::LocalTransform t;
    t.position = Vec3d(5.0, 1.0, 5.0);
    s.world.Create(t, nan_agent);
    s.system->Update(s.world, kNsStep);
    CHECK(s.system->AgentCount() == 0);
    CHECK(s.system->Rejected() == 1);
    // A time that is not a number runs no step.
    CHECK(s.system->Update(s.world, NAN) == 0);
    CHECK(s.system->Update(s.world, -1.0f) == 0);
}

TEST_CASE("NavSystem: the components save and load, and a loaded world goes on the same at every thread count",
          "[nav][system][storage]")
{
    storage::ComponentRegistry registry;
    REQUIRE(storage::RegisterBuiltinComponents(&registry).Ok());
    REQUIRE(RegisterNavComponents(&registry));
    const auto hash_after = [&](usize threads, u64* hash_out, u32* arrived_out)
    {
        NsScene first(2);
        first.Run(200);
        storage::MemoryStore store;
        storage::WorldStorage ws(registry, store);
        REQUIRE(ws.Save(first.world, first.keys, storage::SaveOptions(), nullptr).Ok());

        NsScene second(threads, false);
        REQUIRE(ws.Load(second.world, second.keys, storage::LoadOptions(), nullptr).Ok());
        // The goals, agents and obstacle came back; the system picks them up.
        second.world.Query<ecs::Read<NavAgent>>().ForEach([&](ecs::Entity e, const NavAgent&)
                                                          { second.agents.Push(e); });
        second.world.Query<ecs::Read<NavObstacle>>().ForEach([&](ecs::Entity e, const NavObstacle&)
                                                             { second.obstacle = e; });
        second.Run(700, false);
        *hash_out = second.system->StateHash();
        *arrived_out = second.CountState(CrowdState::Arrived);
        CHECK(second.system->AgentCount() == 50);
        CHECK(second.cache->ObstacleCount() == 1);
    };
    u64 h1 = 0;
    u64 h4 = 0;
    u64 h16 = 0;
    u32 a1 = 0;
    u32 a4 = 0;
    u32 a16 = 0;
    hash_after(1, &h1, &a1);
    hash_after(4, &h4, &a4);
    hash_after(16, &h16, &a16);
    CHECK(h1 == h4);
    CHECK(h1 == h16);
    CHECK(a1 == a4);
    // The uninterrupted run reaches the same outcome: nearly all of them arrive.
    NsScene whole(2);
    whole.Run(900);
    const u32 uninterrupted = whole.CountState(CrowdState::Arrived);
    CHECK(a1 + 8 >= uninterrupted);
    CHECK(uninterrupted + 8 >= a1);
}

TEST_CASE("NavSystem: a goal that cannot be set is told once and the agent stands", "[nav][system]")
{
    NsScene s(2, false);
    const ecs::Entity a = s.AddAgent(5, 5, 30, 5);
    for (u32 f = 0; f < 30; ++f)
    {
        s.system->Update(s.world, kNsStep);
    }
    NavGoal far;
    far.point = Vec3(500, 1, 500);
    s.world.Set(a, far);
    u32 failures = 0;
    for (u32 f = 0; f < 60; ++f)
    {
        s.system->Update(s.world, kNsStep);
        for (const NavEvent& ev : s.system->Events())
        {
            failures += (ev.kind == NavEventKind::PathFailed && ev.entity == a) ? 1 : 0;
        }
    }
    CHECK(failures == 1);
    // The agent no longer walks to its old goal.
    const f64 x = s.world.Get<ecs::LocalTransform>(a)->position.x;
    for (u32 f = 0; f < 90; ++f)
    {
        s.system->Update(s.world, kNsStep);
    }
    CHECK(s.world.Get<ecs::LocalTransform>(a)->position.x - x < 0.1);
}

TEST_CASE("NavSystem: changing an agent again and again does not use up ids", "[nav][system]")
{
    NsScene s(1, false);
    const ecs::Entity a = s.AddAgent(5, 5, 30, 5);
    u32 highest = 0;
    for (u32 f = 0; f < 400; ++f)
    {
        s.world.Get<NavAgent>(a)->max_speed = 3.0f + 0.001f * static_cast<f32>(f);
        s.system->Update(s.world, kNsStep);
        const u32 id = s.system->AgentOf(a);
        highest = id > highest ? id : highest;
    }
    CHECK(highest <= 2);
    CHECK(s.system->GetCrowd().Count() == 1);
}

TEST_CASE("NavSystem: an entity goal's stop distance is from the target, and a teleported entity stays put",
          "[nav][system]")
{
    NsScene s(2, false);
    ecs::LocalTransform t;
    t.position = Vec3d(30.0, 1.0, 20.0);
    const ecs::Entity target = s.world.Create(t);
    REQUIRE(s.keys.Assign(s.world, target, s.generator.Next()).Ok());
    const ecs::Entity a = s.AddAgent(5, 20, 0, 0);
    s.world.Get<NavAgent>(a)->settle_radius = 0.1f;
    NavGoal g;
    g.kind = NavGoalKind::Entity;
    g.target.key = s.keys.KeyOf(target);
    g.stop_distance = 3.0f;
    s.world.Set(a, g);
    bool arrived = false;
    for (u32 f = 0; f < 900 && !arrived; ++f)
    {
        s.system->Update(s.world, kNsStep);
        for (const NavEvent& ev : s.system->Events())
        {
            arrived = arrived || (ev.kind == NavEventKind::Arrived && ev.entity == a);
        }
    }
    REQUIRE(arrived);
    const f32 dx = 30.0f - static_cast<f32>(s.world.Get<ecs::LocalTransform>(a)->position.x);
    CHECK(dx > 2.4f);
    CHECK(dx < 3.4f);
    // A teleport sticks.
    s.world.Get<ecs::LocalTransform>(a)->position = Vec3d(10.0, 1.0, 35.0);
    s.system->Update(s.world, kNsStep);
    const ecs::LocalTransform* now = s.world.Get<ecs::LocalTransform>(a);
    CHECK(Abs(static_cast<f32>(now->position.x) - 10.0f) < 0.5f);
    CHECK(Abs(static_cast<f32>(now->position.z) - 35.0f) < 0.5f);
}
