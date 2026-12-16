// Straight paths, rays, local movement, floods and random points over the loaded mesh.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/scalar.h"
#include "navigation/nav_math.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "navigation/nav_random.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

// A room split by a wall at x = 8 with a door in it (z 7 to 9).
void StDoorWorld(PathWorld* w)
{
    w->Quad(0, 0, 16, 16, 1.0f);
    w->Wall(7.75f, 0, 8.25f, 7);
    w->Wall(7.75f, 9, 8.25f, 16);
    AreaVolume door;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(7, 0, 7), Vec3(9, 4, 9)), kAreaDoor, &door) == Status::Ok);
    w->volumes.Push(door);
}

f32 StLength(const Vector<StraightPoint>& p)
{
    f32 sum = 0.0f;
    for (u32 i = 0; i + 1 < p.Size(); ++i)
    {
        const Vec3& a = p[i].pos;
        const Vec3& b = p[i + 1].pos;
        sum += Sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }
    return sum;
}

// The middle of the shared stretch where a route crosses from polygon a into polygon b.
Vec3 StCrossing(const NavMesh& mesh, PolyRef a, PolyRef b)
{
    const NavTile* tile = mesh.TileOf(a);
    const NavPoly& p = tile->polys[a.Poly()];
    for (u32 e = 0; e < p.count; ++e)
    {
        const Vec3& va = tile->verts[p.verts[e]];
        const Vec3& vb = tile->verts[p.verts[(e + 1) % p.count]];
        const u32 nb = p.neighbors[e];
        if (nb != kNoNeighbor && (nb & kPortalFlag) == 0 && mesh.MakePolyRef(a.ToTileRef(), nb) == b)
        {
            return Vec3((va.x + vb.x) * 0.5f, (va.y + vb.y) * 0.5f, (va.z + vb.z) * 0.5f);
        }
    }
    for (u32 k = 0; k < p.link_count; ++k)
    {
        const NavLink& l = tile->links[p.first_link + k];
        if (l.ref == b)
        {
            const Vec3& va = tile->verts[p.verts[l.edge]];
            const Vec3& vb = tile->verts[p.verts[(l.edge + 1) % p.count]];
            const f32 t = (l.t_min + l.t_max) * 0.5f;
            return Vec3(va.x + (vb.x - va.x) * t, va.y + (vb.y - va.y) * t, va.z + (vb.z - va.z) * t);
        }
    }
    return Vec3(0, 0, 0);
}

}  // namespace

TEST_CASE("NavStraight: an open floor is one segment", "[nav][straight]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    const PolyRef b = w.NearestRef(14.0f, 13.0f);
    // The polygons the straight line walks through are a corridor it fits in whole.
    Vector<PolyRef> corridor;
    RaycastHit line;
    REQUIRE(query.Raycast(a, Vec3(2, 1, 2), Vec3(14, 1, 13), filter, &line, &corridor) == Status::Ok);
    REQUIRE(!line.hit);
    REQUIRE(corridor.Size() > 3);
    CHECK(corridor[corridor.Size() - 1] == b);
    Vector<StraightPoint> path;
    REQUIRE(query.FindStraightPath(Vec3(2, 1, 2), Vec3(14, 1, 13),
                                   Span<const PolyRef>(corridor.Data(), corridor.Size()), 0, &path) == Status::Ok);
    REQUIRE(path.Size() == 2);
    CHECK((path[0].flags & kStraightStart) != 0);
    CHECK((path[1].flags & kStraightEnd) != 0);
    CHECK(path[0].poly == a);
    CHECK(path[1].poly == b);
    CHECK(Abs(path[0].pos.x - 2.0f) < 1.0e-3f);
    CHECK(Abs(path[1].pos.z - 13.0f) < 1.0e-3f);
    // One polygon: a single point that is both ends.
    Vector<PolyRef> one;
    one.Push(a);
    REQUIRE(query.FindStraightPath(Vec3(2, 1, 2), Vec3(2.2f, 1, 2), Span<const PolyRef>(one.Data(), one.Size()), 0,
                                   &path) == Status::Ok);
    REQUIRE(path.Size() == 2);
    CHECK((path[0].flags & kStraightStart) != 0);
    CHECK((path[1].flags & kStraightEnd) != 0);
}

TEST_CASE("NavStraight: a route around the end of a wall bends at its corner", "[nav][straight]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Wall(7.75f, 0, 8.25f, 12);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    const PolyRef b = w.NearestRef(14.0f, 2.0f);
    Vector<PolyRef> corridor;
    REQUIRE(query.FindPath(a, b, Vec3(2, 1, 2), Vec3(14, 1, 2), filter, &corridor, nullptr) == Status::Ok);
    Vector<StraightPoint> path;
    REQUIRE(query.FindStraightPath(Vec3(2, 1, 2), Vec3(14, 1, 2), Span<const PolyRef>(corridor.Data(), corridor.Size()),
                                   0, &path) == Status::Ok);
    // Start, the corners around the wall's end (kept off it by the agent radius; the baked boundary there is a few
    // short edges), end.
    REQUIRE(path.Size() >= 3);
    REQUIRE(path.Size() <= 6);
    CHECK(path[1].pos.x < 8.0f);
    CHECK(path[path.Size() - 2].pos.x > 8.0f);
    for (u32 i = 1; i + 1 < path.Size(); ++i)
    {
        CHECK(path[i].pos.x > 7.0f);
        CHECK(path[i].pos.x < 9.0f);
        CHECK(path[i].pos.z > 11.9f);
        CHECK(path[i].pos.z < 12.8f);
    }
    // Shorter than the line through the crossings of the corridor.
    f32 mids = 0.0f;
    Vec3 prev(2, 1, 2);
    for (u32 i = 0; i + 1 < corridor.Size(); ++i)
    {
        const Vec3 m = StCrossing(w.mesh, corridor[i], corridor[i + 1]);
        mids += Sqrt(DistanceSquaredXZ(prev, m));
        prev = m;
    }
    mids += Sqrt(DistanceSquaredXZ(prev, Vec3(14, 1, 2)));
    CHECK(StLength(path) <= mids + 1.0e-3f);
}

TEST_CASE("NavStraight: on a maze the straight path is no longer than the crossings line and stays on the mesh",
          "[nav][straight]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    const Vector<PolyRef> all = w.AllPolys();
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    u32 seed = 31;
    const auto pick = [&seed, &all]()
    {
        seed = seed * 1664525u + 1013904223u;
        return all[(seed >> 8) % all.Size()];
    };
    u32 checked = 0;
    u32 bent = 0;
    Vector<PolyRef> corridor;
    Vector<StraightPoint> path;
    for (u32 i = 0; i < 600; ++i)
    {
        const PolyRef a = pick();
        const PolyRef b = pick();
        if (!w.mesh.Connected(a, b))
        {
            continue;
        }
        const Vec3 sp = w.Centre(a);
        const Vec3 ep = w.Centre(b);
        REQUIRE(query.FindPath(a, b, sp, ep, filter, &corridor, nullptr) == Status::Ok);
        REQUIRE(query.FindStraightPath(sp, ep, Span<const PolyRef>(corridor.Data(), corridor.Size()), 0, &path) ==
                Status::Ok);
        REQUIRE(path.Size() >= 1);
        CHECK((path[0].flags & kStraightStart) != 0);
        CHECK((path[path.Size() - 1].flags & kStraightEnd) != 0);
        f32 mids = 0.0f;
        Vec3 prev = sp;
        for (u32 k = 0; k + 1 < corridor.Size(); ++k)
        {
            const Vec3 m = StCrossing(w.mesh, corridor[k], corridor[k + 1]);
            mids += Sqrt(DistanceSquaredXZ(prev, m));
            prev = m;
        }
        mids += Sqrt(DistanceSquaredXZ(prev, ep));
        f32 flat = 0.0f;
        for (u32 k = 0; k + 1 < path.Size(); ++k)
        {
            flat += Sqrt(DistanceSquaredXZ(path[k].pos, path[k + 1].pos));
        }
        CHECK(flat <= mids + 1.0e-3f);
        // Every segment can be walked on the surface.
        for (u32 k = 0; k + 1 < path.Size(); ++k)
        {
            RaycastHit hit;
            REQUIRE(query.Raycast(path[k].poly, path[k].pos, path[k + 1].pos, filter, &hit, nullptr) == Status::Ok);
            INFO("pair " << i << " segment " << k);
            CHECK(!hit.hit);
        }
        bent += path.Size() > 2 ? 1u : 0u;
        ++checked;
    }
    CHECK(checked > 100);
    CHECK(bent > 10);
}

TEST_CASE("NavStraight: extra points where the path changes area or polygon", "[nav][straight]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    AreaVolume water;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(6, 0, 0), Vec3(9, 4, 12)), kAreaWater, &water) == Status::Ok);
    w.volumes.Push(water);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    const PolyRef a = w.NearestRef(2.0f, 4.0f);
    const PolyRef b = w.NearestRef(14.0f, 4.0f);
    Vector<PolyRef> corridor;
    REQUIRE(query.FindPath(a, b, Vec3(2, 1, 4), Vec3(14, 1, 4), filter, &corridor, nullptr) == Status::Ok);
    const Span<const PolyRef> span(corridor.Data(), corridor.Size());
    Vector<StraightPoint> plain;
    Vector<StraightPoint> areas;
    Vector<StraightPoint> every;
    REQUIRE(query.FindStraightPath(Vec3(2, 1, 4), Vec3(14, 1, 4), span, 0, &plain) == Status::Ok);
    REQUIRE(query.FindStraightPath(Vec3(2, 1, 4), Vec3(14, 1, 4), span, kStraightAreaCrossings, &areas) == Status::Ok);
    REQUIRE(query.FindStraightPath(Vec3(2, 1, 4), Vec3(14, 1, 4), span, kStraightAllCrossings, &every) == Status::Ok);
    CHECK(plain.Size() == 2);
    REQUIRE(areas.Size() >= 4);
    CHECK(every.Size() >= areas.Size());
    CHECK(every.Size() == corridor.Size() + 1);
    // The points keep the path's length and its order along X.
    CHECK(Abs(StLength(areas) - StLength(plain)) < 1.0e-2f);
    CHECK(Abs(StLength(every) - StLength(plain)) < 1.0e-2f);
    u32 near_start = 0;
    u32 near_end = 0;
    for (const StraightPoint& p : areas)
    {
        near_start += Abs(p.pos.x - 6.0f) < 0.6f ? 1u : 0u;
        near_end += Abs(p.pos.x - 9.0f) < 0.6f ? 1u : 0u;
    }
    CHECK(near_start >= 1);
    CHECK(near_end >= 1);
    for (u32 i = 0; i + 1 < every.Size(); ++i)
    {
        CHECK(every[i].pos.x <= every[i + 1].pos.x + 1.0e-3f);
    }
}

TEST_CASE("NavStraight: refusals", "[nav][straight]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 256);
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    const PolyRef b = w.NearestRef(14.0f, 14.0f);
    Vector<StraightPoint> path;
    path.Push(StraightPoint());
    Vector<PolyRef> none;
    CHECK(query.FindStraightPath(Vec3(2, 1, 2), Vec3(3, 1, 2), Span<const PolyRef>(none.Data(), none.Size()), 0,
                                 &path) == Status::InvalidParam);
    CHECK(path.Size() == 0);
    Vector<PolyRef> stale;
    stale.Push(PolyRef());
    CHECK(query.FindStraightPath(Vec3(2, 1, 2), Vec3(3, 1, 2), Span<const PolyRef>(stale.Data(), stale.Size()), 0,
                                 &path) == Status::Stale);
    Vector<PolyRef> apart;  // two polygons that do not touch
    apart.Push(a);
    apart.Push(b);
    CHECK(query.FindStraightPath(Vec3(2, 1, 2), Vec3(14, 1, 14), Span<const PolyRef>(apart.Data(), apart.Size()), 0,
                                 &path) == Status::InvalidParam);
    CHECK(path.Size() == 0);
    Vector<PolyRef> one;
    one.Push(a);
    CHECK(query.FindStraightPath(Vec3(NAN, 1, 2), Vec3(3, 1, 2), Span<const PolyRef>(one.Data(), one.Size()), 0,
                                 &path) == Status::InvalidParam);
    CHECK(query.FindStraightPath(Vec3(2, 1, 2), Vec3(3, 1, 2), Span<const PolyRef>(one.Data(), one.Size()), 99,
                                 &path) == Status::InvalidParam);
}

TEST_CASE("NavRaycast: walls, the edge of the mesh, doors and starts off the mesh", "[nav][raycast]")
{
    PathWorld w;
    StDoorWorld(&w);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 4096);
    Filter open;
    const PolyRef left = w.NearestRef(3.0f, 8.0f);
    RaycastHit hit;
    Vector<PolyRef> visited;
    // Through the doorway to the other room, across a tile border.
    REQUIRE(query.Raycast(left, Vec3(3, 1, 8), Vec3(13, 1, 8), open, &hit, &visited) == Status::Ok);
    CHECK(!hit.hit);
    CHECK(hit.t == 1.0f);
    REQUIRE(visited.Size() >= 3);
    CHECK(visited[0] == left);
    // Into the wall beside the doorway.
    REQUIRE(query.Raycast(w.NearestRef(3.0f, 4.0f), Vec3(3, 1, 4), Vec3(13, 1, 4), open, &hit, &visited) == Status::Ok);
    CHECK(hit.hit);
    CHECK(hit.t > 0.3f);
    CHECK(hit.t < 0.55f);  // the wall's face is at x = 7.5 after the agent's radius: t = 0.45
    CHECK(hit.normal.x > 0.9f);
    CHECK(Abs(hit.normal.z) < 0.1f);
    // Off the edge of the floor to the left.
    REQUIRE(query.Raycast(w.NearestRef(3.0f, 4.0f), Vec3(3, 1, 4), Vec3(-20, 1, 4), open, &hit, nullptr) == Status::Ok);
    CHECK(hit.hit);
    CHECK(hit.normal.x < -0.9f);
    CHECK(hit.t > 0.1f);
    CHECK(hit.t < 0.25f);
    // A ray along the floor parallel to the walls does not hit.
    REQUIRE(query.Raycast(w.NearestRef(3.0f, 2.0f), Vec3(3, 1, 2), Vec3(3, 1, 14), open, &hit, nullptr) == Status::Ok);
    CHECK(!hit.hit);
    // A door the filter closes is a wall.
    Filter shut;
    shut.exclude_flags = kFlagDoor;
    REQUIRE(query.Raycast(left, Vec3(3, 1, 8), Vec3(13, 1, 8), shut, &hit, &visited) == Status::Ok);
    CHECK(hit.hit);
    CHECK(hit.t > 0.3f);
    CHECK(hit.t < 0.5f);
    // A segment that never touches the polygon starts off the mesh: a hit at once.
    REQUIRE(query.Raycast(left, Vec3(-5, 1, -5), Vec3(-5, 1, 10), open, &hit, nullptr) == Status::Ok);
    CHECK(hit.hit);
    CHECK(hit.t == 0.0f);
    // Refusals.
    CHECK(query.Raycast(PolyRef(), Vec3(3, 1, 8), Vec3(13, 1, 8), open, &hit, nullptr) == Status::Stale);
    CHECK(query.Raycast(left, Vec3(NAN, 1, 8), Vec3(13, 1, 8), open, &hit, nullptr) == Status::InvalidParam);
}

TEST_CASE("NavMove: sliding along a wall and through a door", "[nav][move]")
{
    PathWorld w;
    StDoorWorld(&w);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 4096);
    Filter open;
    const PolyRef left = w.NearestRef(3.0f, 8.0f);
    Vec3 out;
    Vector<PolyRef> visited;
    // Inside the room: it arrives.
    REQUIRE(query.MoveAlongSurface(left, Vec3(3, 1, 8), Vec3(5, 1, 10), open, &out, &visited) == Status::Ok);
    CHECK(Abs(out.x - 5.0f) < 1.0e-2f);
    CHECK(Abs(out.z - 10.0f) < 1.0e-2f);
    REQUIRE(visited.Size() >= 1);
    CHECK(visited[0] == left);
    Vec3 closest;
    bool over = false;
    REQUIRE(w.mesh.ClosestPointOnPoly(visited[visited.Size() - 1], out, &closest, &over) == Status::Ok);
    CHECK(over);
    // Toward the wall: it stops at the wall's face, at the target's height along the wall.
    REQUIRE(query.MoveAlongSurface(w.NearestRef(6.0f, 4.0f), Vec3(6, 1, 4), Vec3(10, 1, 5), open, &out, &visited) ==
            Status::Ok);
    CHECK(out.x > 7.2f);
    CHECK(out.x < 7.8f);
    CHECK(Abs(out.z - 5.0f) < 0.6f);
    // Through the door.
    REQUIRE(query.MoveAlongSurface(left, Vec3(3, 1, 8), Vec3(13, 1, 8), open, &out, &visited) == Status::Ok);
    CHECK(Abs(out.x - 13.0f) < 1.0e-2f);
    CHECK(visited.Size() >= 3);
    // The door closed: it stops in front.
    Filter shut;
    shut.exclude_flags = kFlagDoor;
    REQUIRE(query.MoveAlongSurface(left, Vec3(3, 1, 8), Vec3(13, 1, 8), shut, &out, &visited) == Status::Ok);
    CHECK(out.x < 7.8f);
    // Off the floor: the nearest place on the edge.
    REQUIRE(query.MoveAlongSurface(left, Vec3(3, 1, 8), Vec3(-5, 1, 8), open, &out, &visited) == Status::Ok);
    CHECK(out.x > 0.0f);
    CHECK(out.x < 0.8f);
    // Refusals and the pool.
    CHECK(query.MoveAlongSurface(PolyRef(), Vec3(3, 1, 8), Vec3(5, 1, 8), open, &out, &visited) == Status::Stale);
    CHECK(query.MoveAlongSurface(left, Vec3(3, 1, NAN), Vec3(5, 1, 8), open, &out, &visited) == Status::InvalidParam);
    NavMeshQuery tiny(&w.mesh, 2);
    CHECK(tiny.MoveAlongSurface(left, Vec3(3, 1, 8), Vec3(13, 1, 8), open, &out, &visited) == Status::OutOfNodes);
}

TEST_CASE("NavFlood: the polygons within a radius match a brute-force test", "[nav][flood]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    const Vector<PolyRef> all = w.AllPolys();
    NavMeshQuery query(&w.mesh, 4096);
    Filter filter;
    u32 seed = 17;
    const auto unit = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<f32>((seed >> 8) & 0xFFFFu) / 65536.0f;
    };
    for (u32 round = 0; round < 40; ++round)
    {
        const Vec3 centre(1.0f + unit() * 14.0f, 1.0f, 1.0f + unit() * 14.0f);
        const f32 radius = 0.3f + unit() * 6.0f;
        const PolyRef start = w.NearestRef(centre.x, centre.z);
        Vector<PolyRef> found;
        REQUIRE(query.FindPolysAround(start, centre, radius, filter, &found) == Status::Ok);
        REQUIRE(found.Size() >= 1);
        CHECK(found[0] == start);
        for (const PolyRef p : all)
        {
            Vec3 c;
            bool over = false;
            REQUIRE(w.mesh.ClosestPointOnPoly(p, centre, &c, &over) == Status::Ok);
            const f32 d = Sqrt(DistanceSquaredXZ(c, centre));
            bool in = false;
            for (const PolyRef f : found)
            {
                in = in || f == p;
            }
            if (d < radius - 1.0e-3f)
            {
                CHECK(in);
            }
            else if (d > radius + 1.0e-3f && p != start)
            {
                CHECK(!in);
            }
        }
        Vector<PolyRef> again;
        REQUIRE(query.FindPolysAround(start, centre, radius, filter, &again) == Status::Ok);
        REQUIRE(again.Size() == found.Size());
        for (u32 i = 0; i < found.Size(); ++i)
        {
            REQUIRE(again[i] == found[i]);
        }
    }
    const PolyRef any = all[0];
    Vector<PolyRef> out;
    CHECK(query.FindPolysAround(any, Vec3(1, 1, 1), -1.0f, filter, &out) == Status::InvalidParam);
    CHECK(query.FindPolysAround(any, Vec3(1, 1, 1), NAN, filter, &out) == Status::InvalidParam);
    CHECK(query.FindPolysAround(PolyRef(), Vec3(1, 1, 1), 1.0f, filter, &out) == Status::Stale);
    NavMeshQuery tiny(&w.mesh, 2);
    CHECK(tiny.FindPolysAround(any, Vec3(8, 1, 8), 100.0f, filter, &out) == Status::OutOfNodes);
    CHECK(out.Size() <= 2);
}

TEST_CASE("NavRandom: points are on the mesh, follow the seed and the filter, and spread by area", "[nav][random]")
{
    PathWorld w;
    StDoorWorld(&w);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 4096);
    Filter filter;
    filter.exclude_flags = kFlagDoor;
    NavRandom a(42);
    NavRandom b(42);
    NavRandom c(43);
    u32 left_side = 0;
    u32 differs = 0;
    for (u32 i = 0; i < 2000; ++i)
    {
        PolyRef ra;
        PolyRef rb;
        PolyRef rc;
        Vec3 pa;
        Vec3 pb;
        Vec3 pc;
        REQUIRE(query.FindRandomPoint(filter, &a, &ra, &pa) == Status::Ok);
        REQUIRE(query.FindRandomPoint(filter, &b, &rb, &pb) == Status::Ok);
        REQUIRE(query.FindRandomPoint(filter, &c, &rc, &pc) == Status::Ok);
        REQUIRE(ra == rb);
        REQUIRE(pa.x == pb.x);
        REQUIRE(pa.z == pb.z);
        differs += (pa.x != pc.x || pa.z != pc.z) ? 1u : 0u;
        Vec3 on;
        bool over = false;
        REQUIRE(w.mesh.ClosestPointOnPoly(ra, pa, &on, &over) == Status::Ok);
        CHECK(DistanceSquaredXZ(on, pa) < 1.0e-6f);
        AreaId area = 0;
        REQUIRE(w.mesh.PolyArea(ra, &area) == Status::Ok);
        CHECK(area != kAreaDoor);
        left_side += pa.x < 8.0f ? 1u : 0u;
    }
    CHECK(differs > 1900);
    // The two halves are about equal in area (the doorway is closed to this filter, a sliver of the left half).
    CHECK(left_side > 850);
    CHECK(left_side < 1150);
    // Nothing passes: no point.
    Filter none;
    none.exclude_flags = kAllFlags;
    PolyRef r;
    CHECK(query.FindRandomPoint(none, &a, &r, nullptr) == Status::NotFound);
    Filter bad;
    bad.agent_type = 5;
    CHECK(query.FindRandomPoint(bad, &a, &r, nullptr) == Status::InvalidParam);
}

TEST_CASE("NavRandom: points around a place stay within the radius", "[nav][random]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    NavMeshQuery query(&w.mesh, 4096);
    Filter filter;
    const Vec3 centre(8, 1, 8);
    const PolyRef start = w.NearestRef(8.0f, 8.0f);
    NavRandom a(7);
    NavRandom b(7);
    for (u32 i = 0; i < 400; ++i)
    {
        PolyRef ra;
        PolyRef rb;
        Vec3 pa;
        Vec3 pb;
        REQUIRE(query.FindRandomPointAround(start, centre, 2.0f, filter, &a, &ra, &pa) == Status::Ok);
        REQUIRE(query.FindRandomPointAround(start, centre, 2.0f, filter, &b, &rb, &pb) == Status::Ok);
        REQUIRE(ra == rb);
        REQUIRE(pa.x == pb.x);
        CHECK(Sqrt(DistanceSquaredXZ(pa, centre)) <= 2.0f + 1.0e-3f);
        Vec3 on;
        bool over = false;
        REQUIRE(w.mesh.ClosestPointOnPoly(ra, pa, &on, &over) == Status::Ok);
        CHECK(DistanceSquaredXZ(on, pa) < 1.0e-6f);
    }
    PolyRef r;
    CHECK(query.FindRandomPointAround(start, centre, 0.0f, filter, &a, &r, nullptr) == Status::InvalidParam);
    CHECK(query.FindRandomPointAround(PolyRef(), centre, 1.0f, filter, &a, &r, nullptr) == Status::Stale);
}
