// Obstacles and tile rebuilds: the mesh follows a changing world and the agents on it find their way round.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "navigation/nav_cache.h"
#include "navigation/nav_crowd.h"
#include "navigation/nav_math.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

constexpr f32 kCcStep = 1.0f / 30.0f;

jobs::Scheduler::Config CcSchedulerConfig(usize participants)
{
    jobs::Scheduler::Config config;
    config.participants = participants;
    config.pin = false;
    return config;
}

// Two rooms joined by two corridors: a short one along z 2..5 and a longer one along z 15..18.
void CcBuildRooms(PathWorld* w)
{
    w->Quad(0, 0, 10, 20, 1.0f);
    w->Quad(30, 0, 40, 20, 1.0f);
    w->Quad(10, 2, 30, 5, 1.0f);
    w->Quad(10, 15, 30, 18, 1.0f);
    w->Bake(40.0f);
}

TileCacheConfig CcConfig(u32 per_frame)
{
    TileCacheConfig c;
    c.rebuilds_per_frame = per_frame;
    return c;
}

void CcDrain(TileCache* cache)
{
    for (u32 i = 0; i < 1000 && cache->Pending() > 0; ++i)
    {
        cache->Update();
    }
    REQUIRE(cache->Pending() == 0);
}

// Walks one agent from the west room to the east room and returns the greatest z it reached on the way.
f32 CcWalk(PathWorld* w, jobs::Scheduler* scheduler, bool* arrived)
{
    CrowdConfig config;
    config.path.max_nodes = 8192;  // a route round an obstacle searches a good part of both rooms
    config.path.search_budget = 20000;
    Crowd crowd(&w->mesh, scheduler, config);
    u32 id = 0;
    CrowdAgentParams p;
    p.follower.arrive_radius = 0.3f;
    REQUIRE(crowd.AddAgent(p, Vec3(5, 1, 3.5f), &id) == Status::Ok);
    REQUIRE(crowd.SetGoal(id, Vec3(35, 1, 3.5f)) == Status::Ok);
    f32 highest = 0.0f;
    for (u32 s = 0; s < 30 * 40; ++s)
    {
        REQUIRE(crowd.Update(kCcStep) == Status::Ok);
        CrowdAgentView v;
        REQUIRE(crowd.Get(id, &v) == Status::Ok);
        highest = v.position.z > highest ? v.position.z : highest;
        if (v.state == CrowdState::Arrived || v.state == CrowdState::Blocked)
        {
            break;
        }
    }
    CrowdAgentView v;
    REQUIRE(crowd.Get(id, &v) == Status::Ok);
    *arrived = v.state == CrowdState::Arrived;
    return highest;
}

// Whether two meshes hold the same tiles, polygon by polygon.
bool CcSameMesh(const PathWorld& a, const PathWorld& b)
{
    for (u32 i = 0; i < a.grid.TileCount(); ++i)
    {
        TileRef ta;
        TileRef tb;
        const bool ha = a.mesh.TileRefAt(0, a.grid.CoordOf(i), &ta) == Status::Ok;
        const bool hb = b.mesh.TileRefAt(0, b.grid.CoordOf(i), &tb) == Status::Ok;
        if (ha != hb)
        {
            return false;
        }
        if (!ha)
        {
            continue;
        }
        const NavTile* x = a.mesh.Tile(ta);
        const NavTile* y = b.mesh.Tile(tb);
        if (x->verts.Size() != y->verts.Size() || x->polys.Size() != y->polys.Size() ||
            x->detail_tris.Size() != y->detail_tris.Size() || x->detail_verts.Size() != y->detail_verts.Size())
        {
            return false;
        }
        for (usize k = 0; k < x->verts.Size(); ++k)
        {
            if (x->verts[k].x != y->verts[k].x || x->verts[k].y != y->verts[k].y || x->verts[k].z != y->verts[k].z)
            {
                return false;
            }
        }
        for (usize k = 0; k < x->polys.Size(); ++k)
        {
            const NavPoly& p = x->polys[k];
            const NavPoly& q = y->polys[k];
            if (p.count != q.count || p.area != q.area || p.flags != q.flags || p.region != q.region)
            {
                return false;
            }
            for (u32 e = 0; e < p.count; ++e)
            {
                if (p.verts[e] != q.verts[e] || p.neighbors[e] != q.neighbors[e])
                {
                    return false;
                }
            }
        }
    }
    return true;
}

}  // namespace

TEST_CASE("NavCache: an obstacle in the short corridor sends agents the long way, and removing it brings them back",
          "[nav][cache]")
{
    PathWorld w;
    CcBuildRooms(&w);
    jobs::Scheduler scheduler(CcSchedulerConfig(2));
    TileCache cache(&w.mesh, &w.grid, &w.set, &w.bins, w.agent, Span<const AreaVolume>(), CcConfig(2), &scheduler);
    bool arrived = false;
    CHECK(CcWalk(&w, &scheduler, &arrived) < 6.0f);
    CHECK(arrived);
    u32 crate = 0;
    REQUIRE(cache.AddBox(Aabb::FromMinMax(Vec3(14, 0, 0), Vec3(26, 3, 8)), &crate) == Status::Ok);
    CHECK(crate == 1);
    CHECK(cache.Pending() > 0);
    CHECK(cache.Pending() > 2);  // the update rate spreads the rebuild over frames
    CHECK(cache.Update() == 2);
    CcDrain(&cache);
    CHECK(CcWalk(&w, &scheduler, &arrived) > 12.0f);
    CHECK(arrived);
    REQUIRE(cache.RemoveObstacle(crate) == Status::Ok);
    CHECK(cache.RemoveObstacle(crate) == Status::NotFound);
    CcDrain(&cache);
    CHECK(CcWalk(&w, &scheduler, &arrived) < 6.0f);
    CHECK(arrived);
}

TEST_CASE("NavCache: a rebuilt tile equals a fresh bake with the obstacle in", "[nav][cache]")
{
    PathWorld a;
    CcBuildRooms(&a);
    jobs::Scheduler scheduler(CcSchedulerConfig(4));
    TileCache cache(&a.mesh, &a.grid, &a.set, &a.bins, a.agent, Span<const AreaVolume>(), CcConfig(256), &scheduler);
    u32 id = 0;
    REQUIRE(cache.AddCylinder(Vec3(20, 0, 3.5f), 1.0f, 0.0f, 3.0f, &id) == Status::Ok);
    u32 id2 = 0;
    REQUIRE(cache.AddOrientedBox(Vec3(5, 2, 10), Vec3(1.5f, 1.0f, 0.5f), Vec3(1, 0, 1), &id2) == Status::Ok);
    CcDrain(&cache);
    PathWorld b;
    AreaVolume v;
    REQUIRE(MakeCylinderVolume(Vec3(20, 0, 3.5f), 1.0f + a.agent.radius, 0.0f, 3.0f, kAreaNotWalkable, &v) ==
            Status::Ok);
    b.volumes.Push(v);
    // The turned box, as the cache makes it: forward (1, 0, 1) normalized, grown by the agent's radius.
    const f32 f = 1.0f / Sqrt(2.0f);
    const f32 hx = 1.5f + a.agent.radius;
    const f32 hz = 0.5f + a.agent.radius;
    Vec3 corners[4];
    const f32 sx[4] = {1, 1, -1, -1};
    const f32 sz[4] = {1, -1, -1, 1};
    for (u32 i = 0; i < 4; ++i)
    {
        corners[i] = Vec3(5 + f * hx * sx[i] + f * hz * sz[i], 0, 10 + f * hx * sx[i] + -f * hz * sz[i]);
    }
    AreaVolume box;
    REQUIRE(MakePolygonVolume(Span<const Vec3>(corners, 4), 1.0f, 3.0f, kAreaNotWalkable, &box) == Status::Ok);
    b.volumes.Push(box);
    CcBuildRooms(&b);
    CHECK(CcSameMesh(a, b));
    // And with both obstacles gone it is the mesh nobody touched.
    REQUIRE(cache.RemoveObstacle(id) == Status::Ok);
    REQUIRE(cache.RemoveObstacle(id2) == Status::Ok);
    CcDrain(&cache);
    PathWorld c;
    CcBuildRooms(&c);
    CHECK(CcSameMesh(a, c));
    CHECK(!CcSameMesh(b, c));  // the comparison does tell meshes apart
}

TEST_CASE("NavCache: changed geometry is rebuilt from the sources again", "[nav][cache]")
{
    PathWorld a;
    CcBuildRooms(&a);
    jobs::Scheduler scheduler(CcSchedulerConfig(2));
    TileCache cache(&a.mesh, &a.grid, &a.set, &a.bins, a.agent, Span<const AreaVolume>(), CcConfig(256), &scheduler);
    u32 id = 0;
    REQUIRE(cache.AddCylinder(Vec3(20, 0, 3.5f), 0.5f, 0.0f, 3.0f, &id) == Status::Ok);
    CcDrain(&cache);
    CHECK(cache.KeptLayers() > 0);
    // A wall (geometry) appears in the long corridor: the host adds it, bins again and names the region.
    a.Wall(22, 14, 24, 19);
    REQUIRE(BinTriangles(a.grid, a.set, nullptr, &a.bins) == Status::Ok);
    REQUIRE(cache.RebuildRegion(Aabb::FromMinMax(Vec3(21, 0, 13), Vec3(25, 4, 20))) == Status::Ok);
    CHECK(cache.Pending() > 0);
    CcDrain(&cache);
    // The result is a fresh bake of the new geometry with the cylinder still there.
    PathWorld b;
    AreaVolume v;
    REQUIRE(MakeCylinderVolume(Vec3(20, 0, 3.5f), 0.5f + b.agent.radius, 0.0f, 3.0f, kAreaNotWalkable, &v) ==
            Status::Ok);
    b.volumes.Push(v);
    b.Quad(0, 0, 10, 20, 1.0f);
    b.Quad(30, 0, 40, 20, 1.0f);
    b.Quad(10, 2, 30, 5, 1.0f);
    b.Quad(10, 15, 30, 18, 1.0f);
    b.Wall(22, 14, 24, 19);
    b.Bake(40.0f);
    CHECK(CcSameMesh(a, b));
    CHECK(cache.RebuildRegion(Aabb::FromMinMax(Vec3(1, 1, 1), Vec3(0, 0, 0))) == Status::InvalidParam);
}

TEST_CASE("NavCache: adding and removing a thousand obstacles leaves the mesh as it was", "[nav][cache]")
{
    PathWorld a;
    a.Quad(0, 0, 24, 24, 1.0f);
    a.Bake(24.0f);
    PathWorld untouched;
    untouched.Quad(0, 0, 24, 24, 1.0f);
    untouched.Bake(24.0f);
    jobs::Scheduler scheduler(CcSchedulerConfig(4));
    TileCacheConfig config = CcConfig(256);
    config.max_obstacles = 64;
    TileCache cache(&a.mesh, &a.grid, &a.set, &a.bins, a.agent, Span<const AreaVolume>(), config, &scheduler);
    u32 seed = 99;
    const auto next = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<f32>((seed >> 8) & 0xFFFFu) / 65535.0f;
    };
    Vector<u32> held;
    u32 last = 0;
    for (u32 i = 0; i < 1000; ++i)
    {
        u32 id = 0;
        REQUIRE(cache.AddCylinder(Vec3(2 + next() * 20, 0, 2 + next() * 20), 0.5f + next(), 0.0f, 3.0f, &id) ==
                Status::Ok);
        REQUIRE(id > last);  // ids only grow
        last = id;
        held.Push(id);
        if (held.Size() >= 40)
        {
            for (const u32 h : held)
            {
                REQUIRE(cache.RemoveObstacle(h) == Status::Ok);
            }
            held.Clear();
            CcDrain(&cache);
        }
    }
    for (const u32 h : held)
    {
        REQUIRE(cache.RemoveObstacle(h) == Status::Ok);
    }
    CcDrain(&cache);
    CHECK(cache.ObstacleCount() == 0);
    CHECK(cache.FailedRebuilds() == 0);
    CHECK(a.mesh.TileCount() == untouched.mesh.TileCount());
    CHECK(CcSameMesh(a, untouched));
    // The limit holds.
    u32 id = 0;
    for (u32 i = 0; i < 64; ++i)
    {
        REQUIRE(cache.AddCylinder(Vec3(12, 0, 12), 0.5f, 0.0f, 3.0f, &id) == Status::Ok);
    }
    CHECK(cache.AddCylinder(Vec3(12, 0, 12), 0.5f, 0.0f, 3.0f, &id) == Status::Budget);
    CHECK(id == 0);
    CHECK(cache.AddCylinder(Vec3(12, 0, 12), -1.0f, 0.0f, 3.0f, &id) == Status::InvalidParam);
    CHECK(cache.AddBox(Aabb::FromMinMax(Vec3(1, 1, 1), Vec3(0, 0, 0)), &id) == Status::InvalidParam);
    CHECK(cache.AddOrientedBox(Vec3(5, 1, 5), Vec3(1, 1, 1), Vec3(0, 0, 0), &id) == Status::InvalidParam);
}

TEST_CASE("NavCache: tiles rebuilt under 100 walking agents give the same state at any thread count", "[nav][cache]")
{
    u64 hashes[3] = {};
    const usize threads[3] = {1, 4, 16};
    u32 held_most = 0;
    for (u32 run = 0; run < 3; ++run)
    {
        PathWorld w;
        w.Quad(0, 0, 60, 60, 1.0f);
        w.Bake(60.0f);
        jobs::Scheduler scheduler(CcSchedulerConfig(threads[run]));
        TileCache cache(&w.mesh, &w.grid, &w.set, &w.bins, w.agent, Span<const AreaVolume>(), CcConfig(2), &scheduler);
        CrowdConfig config;
        config.replans_per_update = 4;
        Crowd crowd(&w.mesh, &scheduler, config);
        Vector<u32> ids;
        for (u32 i = 0; i < 100; ++i)
        {
            const bool left = i % 2 == 0;
            const f32 col = static_cast<f32>((i / 2) % 10) * 2.0f;
            const f32 z = 10.0f + static_cast<f32>((i / 2) / 10) * 2.0f;
            CrowdAgentParams p;
            p.follower.stuck_time = 4.0f;
            p.settle_radius = 1.0f;
            u32 id = 0;
            REQUIRE(crowd.AddAgent(p, Vec3(left ? 3.0f + col : 57.0f - col, 1, z), &id) == Status::Ok);
            REQUIRE(crowd.SetGoal(id, Vec3(left ? 57.0f - col : 3.0f + col, 1, 55.0f - z)) == Status::Ok);
            ids.Push(id);
        }
        u32 crate = 0;
        for (u32 s = 0; s < 900; ++s)
        {
            if (s == 60)
            {
                REQUIRE(cache.AddCylinder(Vec3(30, 0, 25), 3.0f, 0.0f, 3.0f, &crate) == Status::Ok);
            }
            if (s == 200)
            {
                REQUIRE(cache.RemoveObstacle(crate) == Status::Ok);
            }
            if (s == 300)
            {
                REQUIRE(cache.RebuildRegion(Aabb::FromMinMax(Vec3(20, 0, 20), Vec3(40, 4, 40))) == Status::Ok);
            }
            cache.Update();
            REQUIRE(crowd.Update(kCcStep) == Status::Ok);
            held_most = crowd.HeldBack() > held_most ? crowd.HeldBack() : held_most;
        }
        hashes[run] = crowd.StateHash();
        u32 failed = 0;
        u32 arrived = 0;
        for (const u32 id : ids)
        {
            CrowdAgentView v;
            REQUIRE(crowd.Get(id, &v) == Status::Ok);
            failed += v.state == CrowdState::Failed ? 1u : 0u;
            arrived += v.state == CrowdState::Arrived ? 1u : 0u;
        }
        CHECK(failed == 0);
        CHECK(arrived >= 95);
        CHECK(cache.FailedRebuilds() == 0);
    }
    CHECK(hashes[1] == hashes[0]);
    CHECK(hashes[2] == hashes[0]);
    CHECK(held_most > 0);  // more routes went stale in one update than the limit lets search again
}
