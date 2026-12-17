// Path following: the corridor kept up to date while an agent walks, the follower's steering, speed profile and
// off-mesh crossings, and its replan rules.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "lang/scalar.h"
#include "navigation/nav_math.h"
#include "navigation/path_follow.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

constexpr f32 kStep = 1.0f / 60.0f;

f32 FlDist(const Vec3& a, const Vec3& b)
{
    return Sqrt(DistanceSquaredXZ(a, b));
}

// Whether a position is over the polygon the follower says it is in.
bool FlOnMesh(const PathWorld& w, const PathFollower& f)
{
    Vec3 closest;
    bool over = false;
    if (w.mesh.ClosestPointOnPoly(f.Corridor().FirstPoly(), f.Position(), &closest, &over) != Status::Ok)
    {
        return false;
    }
    return FlDist(closest, f.Position()) < 0.02f;
}

// A maze world with a reachable far corner pair.
struct FlMaze
{
    PathWorld w;
    Vec3 from = Vec3(3, 1, 3);
    Vec3 to = Vec3(21, 1, 21);
    FlMaze()
    {
        PBuildMaze(&w, 3);  // seed 3: the far corner is reachable
        w.Bake(24.0f);
        // The farthest of the room centres that the start can reach.
        const PolyRef start = w.NearestRef(from.x, from.z);
        f32 best = 0.0f;
        for (u32 rz = 0; rz < 4; ++rz)
        {
            for (u32 rx = 0; rx < 4; ++rx)
            {
                const Vec3 c(static_cast<f32>(rx) * 6.0f + 3.0f, 1, static_cast<f32>(rz) * 6.0f + 3.0f);
                if (w.mesh.Connected(start, w.NearestRef(c.x, c.z)) && FlDist(from, c) > best)
                {
                    best = FlDist(from, c);
                    to = c;
                }
            }
        }
    }
};

u64 FlHash(u64 h, f32 v)
{
    u32 bits = 0;
    MemCopy(&bits, &v, 4);
    return (h ^ bits) * 1099511628211ull;
}

}  // namespace

TEST_CASE("NavFollow: an agent walks a maze to its goal and never leaves the mesh", "[nav][follow]")
{
    FlMaze m;
    NavMeshQuery query(&m.w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    PathFollower f;
    REQUIRE(f.Place(query, filter, m.from) == Status::Ok);
    REQUIRE(f.SetTarget(query, filter, m.to) == Status::Ok);
    CHECK(f.State() == FollowState::Following);
    Vec3 last = f.Position();
    f32 travelled = 0.0f;
    u32 steps = 0;
    f32 max_speed_seen = 0.0f;
    f32 prev_speed = 0.0f;
    while (f.State() == FollowState::Following && steps < 60 * 120)
    {
        f.Update(query, filter, kStep);
        ++steps;
        REQUIRE(FlOnMesh(m.w, f));
        travelled += FlDist(last, f.Position());
        last = f.Position();
        const Vec3 v = f.Velocity();
        const f32 speed = Sqrt(v.x * v.x + v.z * v.z);
        max_speed_seen = speed > max_speed_seen ? speed : max_speed_seen;
        if (f.State() == FollowState::Following)  // arriving stops it at once
        {
            REQUIRE(Abs(speed - prev_speed) <= f.Config().max_accel * kStep + 1.0e-3f);
        }
        prev_speed = speed;
    }
    CHECK(f.State() == FollowState::Arrived);
    CHECK(FlDist(f.Position(), m.to) < 0.3f);
    CHECK(max_speed_seen <= f.Config().max_speed + 1.0e-3f);
    CHECK(travelled >= FlDist(m.from, m.to));
    CHECK(travelled < 4.0f * FlDist(m.from, m.to));  // it does not wander
}

TEST_CASE("NavFollow: the same steps give the same positions", "[nav][follow]")
{
    u64 hashes[2] = {};
    for (u32 run = 0; run < 2; ++run)
    {
        FlMaze m;
        NavMeshQuery query(&m.w.mesh, 4096);
        query.SetBudget(100000);
        Filter filter;
        PathFollower f;
        REQUIRE(f.Place(query, filter, m.from) == Status::Ok);
        REQUIRE(f.SetTarget(query, filter, m.to) == Status::Ok);
        u64 h = 1469598103934665603ull;
        for (u32 i = 0; i < 60 * 40 && f.State() == FollowState::Following; ++i)
        {
            f.Update(query, filter, kStep);
            h = FlHash(FlHash(FlHash(h, f.Position().x), f.Position().y), f.Position().z);
        }
        hashes[run] = h;
    }
    CHECK(hashes[0] == hashes[1]);
}

TEST_CASE("NavFollow: the target moved mid-walk is followed, near moves only bend the end", "[nav][follow]")
{
    PathWorld w;
    w.Quad(0, 0, 30, 30, 1.0f);
    w.Bake(30.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    PathFollower f;
    REQUIRE(f.Place(query, filter, Vec3(2, 1, 2)) == Status::Ok);
    REQUIRE(f.SetTarget(query, filter, Vec3(25, 1, 5)) == Status::Ok);
    for (u32 i = 0; i < 120; ++i)
    {
        f.Update(query, filter, kStep);
    }
    const Vec3 end_before = f.Corridor().Target();
    REQUIRE(f.MoveTarget(query, filter, Vec3(25, 1, 5.4f)) == Status::Ok);  // near: the end bends
    CHECK(FlDist(f.Corridor().Target(), end_before) > 0.2f);
    CHECK(FlDist(f.Corridor().Target(), Vec3(25, 1, 5.4f)) < 0.3f);
    REQUIRE(f.MoveTarget(query, filter, Vec3(5, 1, 25)) == Status::Ok);  // far: searched again
    CHECK(FlDist(f.Corridor().Target(), Vec3(5, 1, 25)) < 0.3f);
    for (u32 i = 0; i < 60 * 30 && f.State() == FollowState::Following; ++i)
    {
        f.Update(query, filter, kStep);
    }
    CHECK(f.State() == FollowState::Arrived);
    CHECK(FlDist(f.Position(), Vec3(5, 1, 25)) < 0.3f);
    // Without the rule a far move only bends the end: the agent still gets as near as the corridor allows.
    FollowerConfig cfg;
    cfg.replan_flags = kReplanInvalid | kReplanBlocked;
    PathFollower g(cfg);
    REQUIRE(g.Place(query, filter, Vec3(2, 1, 2)) == Status::Ok);
    REQUIRE(g.SetTarget(query, filter, Vec3(25, 1, 5)) == Status::Ok);
    const PolyRef last_poly = g.Corridor().LastPoly();
    REQUIRE(g.MoveTarget(query, filter, Vec3(5, 1, 25)) == Status::Ok);
    CHECK(g.Corridor().LastPoly() == last_poly);
}

TEST_CASE("NavFollow: a target that cannot be reached ends blocked at the nearest place", "[nav][follow]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Quad(12, 0, 20, 8, 1.0f);
    w.Bake(20.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    PathFollower f;
    REQUIRE(f.Place(query, filter, Vec3(2, 1, 4)) == Status::Ok);
    CHECK(f.SetTarget(query, filter, Vec3(16, 1, 4)) == Status::PartialPath);
    for (u32 i = 0; i < 60 * 20 && f.State() == FollowState::Following; ++i)
    {
        f.Update(query, filter, kStep);
    }
    CHECK(f.State() == FollowState::Blocked);
    CHECK(f.Position().x > 6.5f);
    CHECK(f.Position().x < 8.1f);
    // Nothing near the target: refused.
    CHECK(f.SetTarget(query, filter, Vec3(40, 1, 40)) == Status::NotFound);
    CHECK(f.State() == FollowState::Idle);
}

TEST_CASE("NavFollow: an agent crosses a door link and a closed door sends it round", "[nav][follow][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Wall(7.75f, 0, 8.25f, 12);
    w.Bake(16.0f);
    OffMeshLink door;
    door.start = Vec3(7, 1, 8);
    door.end = Vec3(9, 1, 8);
    door.radius = 0.6f;
    door.two_way = true;
    door.area = kAreaDoor;
    door.flags = kFlagDoor;
    door.user_id = 42;
    u32 id = 0;
    REQUIRE(w.mesh.AddOffMeshLink(0, door, &id) == Status::Ok);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    SECTION("through the door")
    {
        PathFollower f;
        REQUIRE(f.Place(query, filter, Vec3(3, 1, 8)) == Status::Ok);
        REQUIRE(f.SetTarget(query, filter, Vec3(13, 1, 8)) == Status::Ok);
        bool crossed = false;
        for (u32 i = 0; i < 60 * 30 && (f.State() == FollowState::Following || f.State() == FollowState::Traversing);
             ++i)
        {
            f.Update(query, filter, kStep);
            if (f.State() == FollowState::Traversing)
            {
                crossed = true;
                CHECK(f.CurrentTraversal().user_id == 42);
                CHECK(f.Velocity().x == 0.0f);
            }
        }
        CHECK(crossed);
        CHECK(f.State() == FollowState::Arrived);
        CHECK(FlDist(f.Position(), Vec3(13, 1, 8)) < 0.3f);
    }
    SECTION("the host plays the crossing")
    {
        FollowerConfig cfg;
        cfg.manual_traverse = true;
        PathFollower f(cfg);
        REQUIRE(f.Place(query, filter, Vec3(3, 1, 8)) == Status::Ok);
        REQUIRE(f.SetTarget(query, filter, Vec3(13, 1, 8)) == Status::Ok);
        for (u32 i = 0; i < 60 * 30 && f.State() == FollowState::Following; ++i)
        {
            f.Update(query, filter, kStep);
        }
        REQUIRE(f.State() == FollowState::Traversing);
        for (u32 i = 0; i < 120; ++i)
        {
            f.Update(query, filter, kStep);
        }
        CHECK(f.State() == FollowState::Traversing);  // it waits for the host
        REQUIRE(f.CompleteTraversal(query) == Status::Ok);
        CHECK(f.CompleteTraversal(query) == Status::InvalidParam);
        for (u32 i = 0; i < 60 * 30 && f.State() == FollowState::Following; ++i)
        {
            f.Update(query, filter, kStep);
        }
        CHECK(f.State() == FollowState::Arrived);
    }
    SECTION("the door closes on the way")
    {
        PathFollower f;
        REQUIRE(f.Place(query, filter, Vec3(3, 1, 8)) == Status::Ok);
        REQUIRE(f.SetTarget(query, filter, Vec3(13, 1, 8)) == Status::Ok);
        for (u32 i = 0; i < 30; ++i)
        {
            f.Update(query, filter, kStep);
        }
        REQUIRE(w.mesh.SetOffMeshLinkEnabled(id, false) == Status::Ok);
        for (u32 i = 0; i < 60 * 60 && f.State() == FollowState::Following; ++i)
        {
            f.Update(query, filter, kStep);
            REQUIRE(f.State() != FollowState::Traversing);
        }
        CHECK(f.State() == FollowState::Arrived);  // round the end of the wall
        CHECK(FlDist(f.Position(), Vec3(13, 1, 8)) < 0.3f);
    }
    SECTION("the door closes and replanning is off")
    {
        FollowerConfig cfg;
        cfg.replan_flags = 0;
        PathFollower f(cfg);
        REQUIRE(f.Place(query, filter, Vec3(3, 1, 8)) == Status::Ok);
        REQUIRE(f.SetTarget(query, filter, Vec3(13, 1, 8)) == Status::Ok);
        REQUIRE(w.mesh.SetOffMeshLinkEnabled(id, false) == Status::Ok);
        f.Update(query, filter, kStep);
        CHECK(f.State() == FollowState::Failed);
    }
}

TEST_CASE("NavFollow: the corridor trims as the agent moves and shortcuts open", "[nav][follow]")
{
    PathWorld w;
    w.Quad(0, 0, 30, 30, 1.0f);
    w.Bake(30.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    PathCorridor c;
    const PolyRef start = w.NearestRef(2, 2);
    const PolyRef goal = w.NearestRef(25, 25);
    REQUIRE(c.Reset(start, Vec3(2, 1, 2)) == Status::Ok);
    Vector<PolyRef> path;
    REQUIRE(query.FindPath(start, goal, Vec3(2, 1, 2), Vec3(25, 1, 25), filter, &path, nullptr) == Status::Ok);
    REQUIRE(c.SetPath(Vec3(25, 1, 25), Span<const PolyRef>(path.Data(), path.Size())) == Status::Ok);
    const usize before = c.Path().Size();
    REQUIRE(before >= 3);
    for (u32 i = 0; i < 20; ++i)
    {
        REQUIRE(c.MovePosition(query, Vec3(c.Position().x + 0.7f, 1, c.Position().z + 0.7f), filter) == Status::Ok);
    }
    CHECK(c.Path().Size() < before);
    CHECK(c.LastPoly() == goal);
    CHECK(c.FirstPoly() == w.NearestRef(c.Position().x, c.Position().z));
    // A detour in the corridor is cut by a look at the corner beyond it.
    PathCorridor d;
    REQUIRE(d.Reset(start, Vec3(2, 1, 2)) == Status::Ok);
    REQUIRE(d.SetPath(Vec3(25, 1, 25), Span<const PolyRef>(path.Data(), path.Size())) == Status::Ok);
    REQUIRE(d.OptimizePathVisibility(query, Vec3(25, 1, 25), 100.0f, filter) == Status::Ok);
    CHECK(d.Path().Size() <= path.Size());
    CHECK(d.LastPoly() == goal);
    CHECK(d.OptimizePathVisibility(query, Vec3(25, 1, 25), 0.0f, filter) == Status::InvalidParam);
    REQUIRE(d.OptimizePathTopology(query, filter, 64) == Status::Ok);
    CHECK(query.Budget() == 100000);  // restored
    CHECK(d.FirstPoly() == start);
    CHECK(d.LastPoly() == goal);
    // Relocation and refusals.
    CHECK(d.Relocate(PolyRef(), Vec3(0, 0, 0)) == Status::InvalidParam);
    CHECK(d.SetPath(Vec3(25, 1, 25), Span<const PolyRef>()) == Status::InvalidParam);
    Vector<StraightPoint> corners;
    REQUIRE(d.FindCorners(query, filter, 2, &corners) == Status::Ok);
    CHECK(corners.Size() == 2);
}

TEST_CASE("NavFollow: configuration is checked", "[nav][follow]")
{
    FollowerConfig c;
    CHECK(Validate(c) == Status::Ok);
    c.max_speed = 0.0f;
    CHECK(Validate(c) == Status::InvalidParam);
    c = FollowerConfig();
    c.stuck_ratio = 1.5f;
    CHECK(Validate(c) == Status::InvalidParam);
    c = FollowerConfig();
    c.look_ahead = NAN;
    CHECK(Validate(c) == Status::InvalidParam);
    PathFollower f(c);  // an invalid one gives the defaults
    CHECK(f.Config().max_speed == FollowerConfig().max_speed);
    CHECK(f.SetConfig(c) == Status::InvalidParam);
    // Before Place nothing works, and a bad step changes nothing.
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Bake(8.0f);
    NavMeshQuery query(&w.mesh, 64);
    Filter filter;
    CHECK(f.SetTarget(query, filter, Vec3(4, 1, 4)) == Status::InvalidParam);
    REQUIRE(f.Place(query, filter, Vec3(1, 1, 1)) == Status::Ok);
    REQUIRE(f.SetTarget(query, filter, Vec3(6, 1, 6)) == Status::Ok);
    const Vec3 at = f.Position();
    f.Update(query, filter, 0.0f);
    f.Update(query, filter, 1.0f);
    CHECK(f.Position().x == at.x);
}

TEST_CASE("NavFollow: a path search after a local move does not trip over the old heap", "[nav][follow]")
{
    PathWorld w;
    w.Quad(0, 0, 30, 30, 1.0f);
    w.Bake(30.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    Vector<PolyRef> path;
    const PolyRef a = w.NearestRef(2, 2);
    const PolyRef b = w.NearestRef(25, 25);
    REQUIRE(query.FindPath(a, b, Vec3(2, 1, 2), Vec3(25, 1, 25), filter, &path, nullptr) == Status::Ok);
    Vec3 moved;
    REQUIRE(query.MoveAlongSurface(a, Vec3(2, 1, 2), Vec3(3, 1, 3), filter, &moved, nullptr) == Status::Ok);
    Vector<PolyRef> around;
    REQUIRE(query.FindPolysAround(a, Vec3(2, 1, 2), 3.0f, filter, &around) == Status::Ok);
    CHECK(query.FindPath(a, b, Vec3(2, 1, 2), Vec3(25, 1, 25), filter, &path, nullptr) == Status::Ok);
}

TEST_CASE("NavFollow: a sliced search is dropped by a local move on the same query", "[nav][follow]")
{
    PathWorld w;
    w.Quad(0, 0, 30, 30, 1.0f);
    w.Bake(30.0f);
    NavMeshQuery query(&w.mesh, 4096);
    Filter filter;
    const PolyRef a = w.NearestRef(2, 2);
    const PolyRef b = w.NearestRef(28, 28);
    REQUIRE(query.InitSliced(a, b, Vec3(2, 1, 2), Vec3(28, 1, 28), filter) == Status::Ok);
    u32 used = 0;
    REQUIRE(query.UpdateSliced(2, &used) == Status::InProgress);
    Vec3 moved;
    REQUIRE(query.MoveAlongSurface(a, Vec3(2, 1, 2), Vec3(3, 1, 3), filter, &moved, nullptr) == Status::Ok);
    CHECK(query.UpdateSliced(2, &used) == Status::InvalidParam);
    Vector<PolyRef> path;
    CHECK(query.FinalizeSliced(&path, nullptr) == Status::InvalidParam);
}

TEST_CASE("NavFollow: a target that drifts in small steps is still followed", "[nav][follow]")
{
    PathWorld w;
    w.Quad(0, 0, 30, 30, 1.0f);
    w.Bake(30.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    PathFollower f;
    REQUIRE(f.Place(query, filter, Vec3(2, 1, 2)) == Status::Ok);
    REQUIRE(f.SetTarget(query, filter, Vec3(10, 1, 2)) == Status::Ok);
    Vec3 goal(10, 1, 2);
    for (u32 i = 0; i < 40; ++i)  // 0.5 m a call, replan distance 1 m: 20 m in all
    {
        goal.z += 0.5f;
        REQUIRE(f.MoveTarget(query, filter, goal) == Status::Ok);
        f.Update(query, filter, kStep);
    }
    for (u32 i = 0; i < 60 * 40 && f.State() == FollowState::Following; ++i)
    {
        f.Update(query, filter, kStep);
    }
    CHECK(f.State() == FollowState::Arrived);
    CHECK(FlDist(f.Position(), goal) < 0.3f);
}

TEST_CASE("NavFollow: a route longer than the corridor is walked to its end", "[nav][follow]")
{
    PathWorld w;
    w.Quad(0, 0, 30, 30, 1.0f);
    w.Bake(30.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    FollowerConfig cfg;
    cfg.corridor_polys = 8;
    PathFollower f(cfg);
    REQUIRE(f.Place(query, filter, Vec3(2, 1, 2)) == Status::Ok);
    REQUIRE(f.SetTarget(query, filter, Vec3(28, 1, 28)) == Status::Ok);
    CHECK(f.Corridor().Path().Size() <= 8);
    for (u32 i = 0; i < 60 * 60 && f.State() == FollowState::Following; ++i)
    {
        f.Update(query, filter, kStep);
    }
    CHECK(f.State() == FollowState::Arrived);  // the end of each cut corridor is a replan, not an arrival
    CHECK(FlDist(f.Position(), Vec3(28, 1, 28)) < 0.3f);
    // A corridor of three polygons that meet at one point cannot make headway: it says so instead of looping.
    cfg.corridor_polys = 3;
    PathFollower g(cfg);
    REQUIRE(g.Place(query, filter, Vec3(2, 1, 2)) == Status::Ok);
    REQUIRE(g.SetTarget(query, filter, Vec3(28, 1, 28)) == Status::Ok);
    CHECK(g.Corridor().Truncated());
    for (u32 i = 0; i < 60 * 60 && g.State() == FollowState::Following; ++i)
    {
        g.Update(query, filter, kStep);
    }
    CHECK(g.State() != FollowState::Following);
}

TEST_CASE("NavFollow: a big step never jumps over the start of a link", "[nav][follow][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Wall(7.75f, 0, 8.25f, 12);
    w.Bake(16.0f);
    OffMeshLink door;
    door.start = Vec3(7, 1, 8);
    door.end = Vec3(9, 1, 8);
    door.radius = 0.6f;
    door.two_way = true;
    REQUIRE(w.mesh.AddOffMeshLink(0, door, nullptr) == Status::Ok);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    FollowerConfig cfg;
    cfg.max_speed = 8.0f;
    PathFollower f(cfg);
    REQUIRE(f.Place(query, filter, Vec3(3, 1, 8)) == Status::Ok);
    REQUIRE(f.SetTarget(query, filter, Vec3(13, 1, 8)) == Status::Ok);
    bool crossed = false;
    for (u32 i = 0; i < 400 && (f.State() == FollowState::Following || f.State() == FollowState::Traversing); ++i)
    {
        f.Update(query, filter, 0.25f);
        crossed = crossed || f.State() == FollowState::Traversing;
    }
    CHECK(crossed);
    CHECK(f.State() == FollowState::Arrived);
}

TEST_CASE("NavFollow: Prepare and Advance make Update, and a chosen velocity never passes the end", "[nav][follow]")
{
    FlMaze m;
    NavMeshQuery query(&m.w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    PathFollower a;
    PathFollower b;
    REQUIRE(a.Place(query, filter, m.from) == Status::Ok);
    REQUIRE(b.Place(query, filter, m.from) == Status::Ok);
    REQUIRE(a.SetTarget(query, filter, m.to) == Status::Ok);
    REQUIRE(b.SetTarget(query, filter, m.to) == Status::Ok);
    for (u32 i = 0; i < 600; ++i)
    {
        a.Update(query, filter, kStep);
        b.Prepare(query, filter, kStep);
        b.Advance(query, filter, kStep, nullptr);
        REQUIRE(a.State() == b.State());
        REQUIRE(a.Position().x == b.Position().x);
        REQUIRE(a.Position().z == b.Position().z);
    }
    // Without a Prepare there is nothing to advance.
    const Vec3 before = b.Position();
    b.Advance(query, filter, kStep, nullptr);
    CHECK(b.Position().x == before.x);
    // A huge velocity toward the goal stops at the goal, and one away from it does not arrive.
    PathFollower c;
    REQUIRE(c.Place(query, filter, m.from) == Status::Ok);
    REQUIRE(c.SetTarget(query, filter, m.to) == Status::Ok);
    for (u32 i = 0; i < 60 * 60 && c.State() == FollowState::Following; ++i)
    {
        c.Prepare(query, filter, kStep);
        const Vec3 v = c.PreferredVelocity();
        const Vec3 fast(v.x * 50.0f, 0.0f, v.z * 50.0f);
        c.Advance(query, filter, kStep, &fast);
        REQUIRE(FlOnMesh(m.w, c));
    }
    CHECK(c.State() == FollowState::Arrived);
    CHECK(FlDist(c.Position(), m.to) < 0.3f);
}

TEST_CASE("NavFollow: AdoptPath takes a searched route and refuses what does not fit", "[nav][follow]")
{
    FlMaze m;
    NavMeshQuery query(&m.w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    PathFollower f;
    Vector<PolyRef> path;
    const PolyRef start = m.w.NearestRef(m.from.x, m.from.z);
    const PolyRef end = m.w.NearestRef(m.to.x, m.to.z);
    REQUIRE(query.FindPath(start, end, m.from, m.to, filter, &path, nullptr) == Status::Ok);
    const Span<const PolyRef> route(path.Data(), path.Size());
    CHECK(f.AdoptPath(query, m.to, end, route, Status::Ok) == Status::InvalidParam);  // before Place
    REQUIRE(f.Place(query, filter, m.from) == Status::Ok);
    CHECK(f.AdoptPath(query, m.to, end, Span<const PolyRef>(), Status::Ok) == Status::InvalidParam);
    CHECK(f.AdoptPath(query, m.to, end, route, Status::Stale) == Status::InvalidParam);
    CHECK(f.State() == FollowState::Idle);
    // A route that does not hold the agent's polygon.
    const Span<const PolyRef> tail(path.Data() + 1, path.Size() - 1);
    CHECK(f.AdoptPath(query, m.to, end, tail, Status::Ok) == Status::InvalidParam);
    // The route from an earlier polygon is trimmed to the agent's.
    REQUIRE(f.AdoptPath(query, m.to, end, route, Status::Ok) == Status::Ok);
    CHECK(f.State() == FollowState::Following);
    for (u32 i = 0; i < 60 * 120 && f.State() == FollowState::Following; ++i)
    {
        f.Update(query, filter, kStep);
    }
    CHECK(f.State() == FollowState::Arrived);
    // A partial route ends blocked.
    PathFollower g;
    REQUIRE(g.Place(query, filter, m.from) == Status::Ok);
    REQUIRE(g.AdoptPath(query, m.to, end, route, Status::PartialPath) == Status::Ok);
    for (u32 i = 0; i < 60 * 120 && g.State() == FollowState::Following; ++i)
    {
        g.Update(query, filter, kStep);
    }
    CHECK(g.State() == FollowState::Blocked);
}
