// The crowd: hundreds of agents with goals, paths, following and avoidance, the same state at any thread count.
#include <catch2/catch_test_macros.hpp>

#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "navigation/nav_crowd.h"
#include "navigation/nav_math.h"
#include "os/os.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

constexpr f32 kCrStep = 1.0f / 30.0f;

jobs::Scheduler::Config CrSchedulerConfig(usize participants)
{
    jobs::Scheduler::Config config;
    config.participants = participants;
    config.pin = false;
    return config;
}

// A 60 m square plaza, baked once.
PathWorld& CrPlaza()
{
    static UniquePtr<PathWorld> world;
    if (world.Get() == nullptr)
    {
        world = MakeUnique<PathWorld>();
        world->Quad(0, 0, 60, 60, 1.0f);
        world->Bake(60.0f);
    }
    return *world;
}

CrowdAgentParams CrParams()
{
    CrowdAgentParams p;
    p.avoid.radius = 0.3f;
    p.avoid.max_speed = 3.0f;
    p.follower.max_speed = 3.0f;
    p.follower.arrive_radius = 0.3f;
    p.follower.stuck_time = 4.0f;
    p.settle_radius = 1.0f;
    return p;
}

// Puts `count` agents in a block of columns at the left (or right) of the plaza, each with the mirrored goal.
void CrFillCrossing(Crowd* crowd, u32 count, Vector<u32>* ids)
{
    for (u32 i = 0; i < count; ++i)
    {
        const bool left = i % 2 == 0;
        const u32 k = i / 2;
        const f32 col = static_cast<f32>(k % 10) * 2.0f;
        const f32 x = left ? 3.0f + col : 57.0f - col;
        const f32 z = 10.0f + static_cast<f32>(k / 10) * 2.0f;
        u32 id = 0;
        REQUIRE(crowd->AddAgent(CrParams(), Vec3(x, 1, z), &id) == Status::Ok);
        const f32 gx = left ? 57.0f - col : 3.0f + col;
        REQUIRE(crowd->SetGoal(id, Vec3(gx, 1, 55.0f - z)) == Status::Ok);
        ids->Push(id);
    }
}

f32 CrDeepestOverlap(const Crowd& crowd, const Vector<u32>& ids)
{
    Vector<Vec3> at;
    for (const u32 id : ids)
    {
        CrowdAgentView v;
        if (crowd.Get(id, &v) == Status::Ok)
        {
            at.Push(v.position);
        }
    }
    f32 deepest = 0.0f;
    for (usize i = 0; i < at.Size(); ++i)
    {
        for (usize j = i + 1; j < at.Size(); ++j)
        {
            const f32 overlap = 0.6f - Sqrt(DistanceSquaredXZ(at[i], at[j]));
            deepest = overlap > deepest ? overlap : deepest;
        }
    }
    return deepest;
}

u32 CrCount(const Crowd& crowd, const Vector<u32>& ids, CrowdState state)
{
    u32 n = 0;
    for (const u32 id : ids)
    {
        CrowdAgentView v;
        n += crowd.Get(id, &v) == Status::Ok && v.state == state ? 1u : 0u;
    }
    return n;
}

}  // namespace

TEST_CASE("NavCrowd: 200 agents cross a plaza without overlapping and arrive", "[nav][crowd]")
{
    PathWorld& w = CrPlaza();
    jobs::Scheduler scheduler(CrSchedulerConfig(4));
    Crowd crowd(&w.mesh, &scheduler, CrowdConfig());
    Vector<u32> ids;
    CrFillCrossing(&crowd, 200, &ids);
    REQUIRE(crowd.Count() == 200);
    f32 deepest = 0.0f;
    for (u32 s = 0; s < 1500; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
        if (s % 5 == 0)
        {
            const f32 d = CrDeepestOverlap(crowd, ids);
            deepest = d > deepest ? d : deepest;
        }
    }
    CHECK(deepest < 0.15f);  // a quarter of the sum of the radii, at the worst moment of the crush
    // A few agents can end jammed behind the ones that arrived first, far from their own places: they report Blocked.
    CHECK(CrCount(crowd, ids, CrowdState::Arrived) >= 195);
    CHECK(CrCount(crowd, ids, CrowdState::Arrived) + CrCount(crowd, ids, CrowdState::Blocked) == 200);
    CHECK(CrCount(crowd, ids, CrowdState::Failed) == 0);
}

TEST_CASE("NavCrowd: the state after 600 steps is the same at 1, 2, 4 and 16 threads and across runs", "[nav][crowd]")
{
    PathWorld& w = CrPlaza();
    const usize threads[5] = {1, 2, 4, 16, 4};
    u64 hashes[5] = {};
    for (u32 run = 0; run < 5; ++run)
    {
        jobs::Scheduler scheduler(CrSchedulerConfig(threads[run]));
        CrowdConfig config;
        config.path.max_active = 8;  // paths come over several frames, so the order of the service matters too
        Crowd crowd(&w.mesh, &scheduler, config);
        Vector<u32> ids;
        CrFillCrossing(&crowd, 120, &ids);
        for (u32 s = 0; s < 600; ++s)
        {
            REQUIRE(crowd.Update(kCrStep) == Status::Ok);
        }
        hashes[run] = crowd.StateHash();
    }
    for (u32 run = 1; run < 5; ++run)
    {
        CHECK(hashes[run] == hashes[0]);
    }
}

TEST_CASE("NavCrowd: agents are removed between steps, with a path request in flight", "[nav][crowd]")
{
    PathWorld& w = CrPlaza();
    jobs::Scheduler scheduler(CrSchedulerConfig(4));
    CrowdConfig config;
    config.path.max_active = 2;
    Crowd crowd(&w.mesh, &scheduler, config);
    Vector<u32> ids;
    CrFillCrossing(&crowd, 40, &ids);
    for (u32 s = 0; s < 3; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
    }
    // Some agents still wait for their path (two searches run at once), some walk.
    CHECK(CrCount(crowd, ids, CrowdState::Waiting) > 0);
    for (u32 i = 0; i < 40; i += 3)
    {
        REQUIRE(crowd.RemoveAgent(ids[i]) == Status::Ok);
    }
    CHECK(crowd.RemoveAgent(ids[0]) == Status::NotFound);
    CHECK(crowd.Count() == 40 - 14);
    CrowdAgentView v;
    CHECK(crowd.Get(ids[0], &v) == Status::NotFound);
    for (u32 s = 0; s < 120; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
    }
    CHECK(CrCount(crowd, ids, CrowdState::Waiting) == 0);
    // A new agent after the removals takes the lowest freed id and walks.
    u32 fresh = 0;
    REQUIRE(crowd.AddAgent(CrParams(), Vec3(30, 1, 30), &fresh) == Status::Ok);
    CHECK(fresh == ids[0]);
    REQUIRE(crowd.SetGoal(fresh, Vec3(30, 1, 40)) == Status::Ok);
    for (u32 s = 0; s < 150; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
    }
    REQUIRE(crowd.Get(fresh, &v) == Status::Ok);
    CHECK(v.state == CrowdState::Arrived);
}

TEST_CASE("NavCrowd: a group goal spreads the agents over distinct places", "[nav][crowd]")
{
    PathWorld& w = CrPlaza();
    jobs::Scheduler scheduler(CrSchedulerConfig(2));
    Crowd crowd(&w.mesh, &scheduler, CrowdConfig());
    Vector<u32> ids;
    for (u32 i = 0; i < 19; ++i)
    {
        u32 id = 0;
        REQUIRE(crowd.AddAgent(CrParams(),
                               Vec3(5.0f + static_cast<f32>(i % 5) * 1.2f, 1, 5.0f + static_cast<f32>(i / 5) * 1.2f),
                               &id) == Status::Ok);
        ids.Push(id);
    }
    const Vec3 centre(40, 1, 40);
    REQUIRE(crowd.SetGroupGoal(Span<const u32>(ids.Data(), ids.Size()), centre, 0.9f) == Status::Ok);
    f32 closest_goals = 100.0f;
    for (usize i = 0; i < ids.Size(); ++i)
    {
        CrowdAgentView a;
        REQUIRE(crowd.Get(ids[i], &a) == Status::Ok);
        for (usize j = i + 1; j < ids.Size(); ++j)
        {
            CrowdAgentView b;
            REQUIRE(crowd.Get(ids[j], &b) == Status::Ok);
            const f32 d = Sqrt(DistanceSquaredXZ(a.goal, b.goal));
            closest_goals = d < closest_goals ? d : closest_goals;
        }
    }
    CHECK(closest_goals > 0.8f);  // neighbouring places of the pattern are 0.9 m apart (the snap moves them a little)
    for (u32 s = 0; s < 30 * 40; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
    }
    CHECK(CrCount(crowd, ids, CrowdState::Arrived) == 19);
    CHECK(CrDeepestOverlap(crowd, ids) < 0.15f);
    // Refusals.
    CHECK(crowd.SetGroupGoal(Span<const u32>(ids.Data(), ids.Size()), Vec3(500, 1, 500), 0.9f) == Status::NotFound);
    const u32 dup[2] = {ids[0], ids[0]};
    CHECK(crowd.SetGroupGoal(Span<const u32>(dup, 2), centre, 0.9f) == Status::InvalidParam);
    CHECK(crowd.SetGroupGoal(Span<const u32>(ids.Data(), ids.Size()), centre, 0.0f) == Status::InvalidParam);
}

TEST_CASE("NavCrowd: direct control, blocked goals and refusals", "[nav][crowd]")
{
    PathWorld w;
    w.Quad(0, 0, 10, 10, 1.0f);
    w.Quad(20, 0, 30, 10, 1.0f);  // an island nobody walks to
    w.Bake(32.0f);
    jobs::Scheduler scheduler(CrSchedulerConfig(2));
    Crowd crowd(&w.mesh, &scheduler, CrowdConfig());
    u32 id = 0;
    REQUIRE(crowd.AddAgent(CrParams(), Vec3(5, 1, 5), &id) == Status::Ok);
    // Direct control into a wall: it slides to a stop on the mesh.
    REQUIRE(crowd.SetVelocityTarget(id, Vec3(2, 0, 0)) == Status::Ok);
    for (u32 s = 0; s < 30 * 6; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
    }
    CrowdAgentView v;
    REQUIRE(crowd.Get(id, &v) == Status::Ok);
    CHECK(v.position.x > 8.5f);
    CHECK(v.position.x < 10.0f);
    // A goal on the island: a partial path, so the agent walks to the nearest place and reports Blocked.
    REQUIRE(crowd.SetGoal(id, Vec3(25, 1, 5)) == Status::Ok);
    for (u32 s = 0; s < 30 * 10; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
    }
    REQUIRE(crowd.Get(id, &v) == Status::Ok);
    CHECK(v.state == CrowdState::Blocked);
    // Clearing the goal stops it.
    REQUIRE(crowd.SetGoal(id, Vec3(2, 1, 2)) == Status::Ok);
    REQUIRE(crowd.ClearGoal(id) == Status::Ok);
    REQUIRE(crowd.Get(id, &v) == Status::Ok);
    CHECK(v.state == CrowdState::Idle);
    // Refusals.
    CHECK(crowd.SetGoal(id, Vec3(500, 1, 500)) == Status::NotFound);
    CHECK(crowd.SetGoal(id, Vec3(NAN, 1, 0)) == Status::InvalidParam);
    CHECK(crowd.SetGoal(77, Vec3(1, 1, 1)) == Status::NotFound);
    CHECK(crowd.SetVelocityTarget(id, Vec3(NAN, 0, 0)) == Status::InvalidParam);
    CHECK(crowd.Update(0.0f) == Status::InvalidParam);
    CHECK(crowd.Update(1.0f) == Status::InvalidParam);
    u32 other = 5;
    CHECK(crowd.AddAgent(CrParams(), Vec3(500, 1, 500), &other) == Status::NotFound);
    CHECK(other == 0);
    CrowdAgentParams bad = CrParams();
    bad.avoid.radius = 0.0f;
    CHECK(crowd.AddAgent(bad, Vec3(5, 1, 5), &other) == Status::InvalidParam);
    CrowdAgentParams manual = CrParams();
    manual.follower.manual_traverse = true;  // a crowd never completes crossings
    CHECK(crowd.AddAgent(manual, Vec3(5, 1, 5), &other) == Status::InvalidParam);
    CrowdConfig config;
    config.max_agents = 1;
    Crowd small(&w.mesh, &scheduler, config);
    REQUIRE(small.AddAgent(CrParams(), Vec3(5, 1, 5), &other) == Status::Ok);
    CHECK(small.AddAgent(CrParams(), Vec3(5, 1, 6), &other) == Status::Budget);
    CHECK(Validate(CrowdConfig()) == Status::Ok);
    config.chunk = 0;
    CHECK(Validate(config) == Status::InvalidParam);
}

TEST_CASE("NavCrowd: distance-based update rates keep the state equal at any thread count", "[nav][crowd]")
{
    PathWorld& w = CrPlaza();
    u64 hashes[3] = {};
    const usize threads[3] = {1, 4, 16};
    u32 arrived = 0;
    for (u32 run = 0; run < 3; ++run)
    {
        jobs::Scheduler scheduler(CrSchedulerConfig(threads[run]));
        CrowdConfig config;
        config.distance_lod = true;
        config.lod_range = 15.0f;
        config.lod_period = 4;
        Crowd crowd(&w.mesh, &scheduler, config);
        crowd.SetFocus(Vec3(5, 1, 30));
        Vector<u32> ids;
        CrFillCrossing(&crowd, 80, &ids);
        for (u32 s = 0; s < 30 * 40; ++s)
        {
            REQUIRE(crowd.Update(kCrStep) == Status::Ok);
        }
        hashes[run] = crowd.StateHash();
        arrived = CrCount(crowd, ids, CrowdState::Arrived);
    }
    CHECK(hashes[1] == hashes[0]);
    CHECK(hashes[2] == hashes[0]);
    CHECK(arrived >= 72);
    // A step too long for the period is refused.
    jobs::Scheduler scheduler(CrSchedulerConfig(1));
    CrowdConfig config;
    config.distance_lod = true;
    config.lod_period = 16;
    Crowd crowd(&w.mesh, &scheduler, config);
    CHECK(crowd.Update(0.1f) == Status::InvalidParam);
    CHECK(crowd.Update(0.01f) == Status::Ok);
}

TEST_CASE("NavCrowd: the cost of one update for 100, 500 and 1000 agents is recorded", "[nav][crowd][bench]")
{
    PathWorld& w = CrPlaza();
    const u32 sizes[3] = {100, 500, 1000};
    for (const u32 size : sizes)
    {
        jobs::Scheduler scheduler(CrSchedulerConfig(4));
        CrowdConfig config;
        config.max_agents = 2048;
        Crowd crowd(&w.mesh, &scheduler, config);
        Vector<u32> ids;
        for (u32 i = 0; i < size; ++i)
        {
            u32 id = 0;
            const f32 x = 2.0f + static_cast<f32>(i % 50) * 1.1f;
            const f32 z = 2.0f + static_cast<f32>(i / 50) * 1.1f;
            REQUIRE(crowd.AddAgent(CrParams(), Vec3(x, 1, z), &id) == Status::Ok);
            REQUIRE(crowd.SetGoal(id, Vec3(60.0f - x, 1, 60.0f - z)) == Status::Ok);
            ids.Push(id);
        }
        for (u32 s = 0; s < 30; ++s)
        {
            REQUIRE(crowd.Update(kCrStep) == Status::Ok);  // paths first
        }
        const u64 begin = os::MonotonicTimeNanos();
        const u32 steps = 30;
        for (u32 s = 0; s < steps; ++s)
        {
            REQUIRE(crowd.Update(kCrStep) == Status::Ok);
        }
        const u64 total = os::MonotonicTimeNanos() - begin;
        out::Print("crowd of %u agents: %.2f ms per update (4 threads)\n", size,
                   static_cast<double>(total) / 1.0e6 / static_cast<double>(steps));
        CHECK(CrCount(crowd, ids, CrowdState::Failed) == 0);
    }
}

TEST_CASE("NavCrowd: an agent that arrived by the follower's radius stays arrived", "[nav][crowd]")
{
    PathWorld& w = CrPlaza();
    jobs::Scheduler scheduler(CrSchedulerConfig(1));
    Crowd crowd(&w.mesh, &scheduler, CrowdConfig());
    CrowdAgentParams p = CrParams();
    p.follower.arrive_radius = 1.0f;
    p.settle_radius = 0.0f;
    u32 id = 0;
    REQUIRE(crowd.AddAgent(p, Vec3(10, 1, 10), &id) == Status::Ok);
    REQUIRE(crowd.SetGoal(id, Vec3(20, 1, 10)) == Status::Ok);
    u32 waits_after_arrival = 0;
    bool arrived = false;
    for (u32 s = 0; s < 30 * 12; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
        CrowdAgentView v;
        REQUIRE(crowd.Get(id, &v) == Status::Ok);
        arrived = arrived || v.state == CrowdState::Arrived;
        waits_after_arrival += arrived && v.state != CrowdState::Arrived ? 1u : 0u;
    }
    CHECK(arrived);
    CHECK(waits_after_arrival == 0);
}

TEST_CASE("NavCrowd: an agent whose goal's tile was replaced while it waited snaps the goal again and arrives",
          "[nav][crowd]")
{
    PathWorld w;
    w.Quad(0, 0, 30, 30, 1.0f);
    w.Bake(30.0f);
    jobs::Scheduler scheduler(CrSchedulerConfig(2));
    Crowd crowd(&w.mesh, &scheduler, CrowdConfig());
    u32 id = 0;
    REQUIRE(crowd.AddAgent(CrParams(), Vec3(3, 1, 3), &id) == Status::Ok);
    REQUIRE(crowd.SetGoal(id, Vec3(27, 1, 27)) == Status::Ok);
    // Every tile is replaced before the first update: the goal's reference, taken in SetGoal, is stale.
    for (u32 i = 0; i < w.grid.TileCount(); ++i)
    {
        w.ReplaceTile(i);
    }
    CrowdAgentView v;
    for (u32 s = 0; s < 900; ++s)
    {
        REQUIRE(crowd.Update(kCrStep) == Status::Ok);
        REQUIRE(crowd.Get(id, &v) == Status::Ok);
        if (v.state == CrowdState::Arrived)
        {
            break;
        }
    }
    CHECK(v.state == CrowdState::Arrived);
}
