// A* over polygons: the cost of the route against a Dijkstra reference over the same crossings on a maze of rooms,
// area costs steering a route, a filter that closes a door, equal-cost routes that resolve the same way every run, the
// budget and the refusals.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "os/os.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

f32 PDist(const Vec3& a, const Vec3& b)
{
    return Sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

struct PNeighbor
{
    PolyRef next;
    Vec3 cross;
};

// The neighbours of a polygon with their crossing points, as the search sees them.
Vector<PNeighbor> PNeighbors(const NavMesh& mesh, PolyRef ref)
{
    Vector<PNeighbor> out;
    const NavTile* tile = mesh.TileOf(ref);
    const NavPoly& p = tile->polys[ref.Poly()];
    for (u32 e = 0; e < p.count; ++e)
    {
        const u32 nb = p.neighbors[e];
        if (nb == kNoNeighbor || (nb & kPortalFlag) != 0)
        {
            continue;
        }
        const Vec3& a = tile->verts[p.verts[e]];
        const Vec3& b = tile->verts[p.verts[(e + 1) % p.count]];
        out.Push(PNeighbor{mesh.MakePolyRef(ref.ToTileRef(), nb),
                           Vec3((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f)});
    }
    for (u32 k = 0; k < p.link_count; ++k)
    {
        const NavLink& l = tile->links[p.first_link + k];
        const Vec3& a = tile->verts[p.verts[l.edge]];
        const Vec3& b = tile->verts[p.verts[(l.edge + 1) % p.count]];
        const f32 t = (l.t_min + l.t_max) * 0.5f;
        out.Push(PNeighbor{l.ref, Vec3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t)});
    }
    return out;
}

// The cheapest cost from a polygon and place to every other polygon's place, by Dijkstra over directed crossings
// (dense ids: the position of a crossing in its polygon's neighbour list).
struct PReference
{
    Vector<u32> base;  // dense id of the first polygon of each tile slot
    Vector<PolyRef> polys;
    Vector<u32> first;  // first crossing id of each dense polygon
    Vector<PNeighbor> crossings;
    Vector<u32> from_poly;  // the dense polygon each crossing leaves
    const NavMesh* mesh = nullptr;

    u32 Dense(PolyRef r) const { return base[r.Tile()] + r.Poly(); }

    void Build(const NavMesh& m, const Vector<PolyRef>& all)
    {
        mesh = &m;
        u32 max_tile = 0;
        for (const PolyRef r : all)
        {
            max_tile = r.Tile() > max_tile ? r.Tile() : max_tile;
        }
        base.Resize(max_tile + 1);
        for (u32 i = 0; i <= max_tile; ++i)
        {
            base[i] = 0;
        }
        u32 total = 0;
        u32 last_tile = 0xFFFFFFFFu;
        for (const PolyRef r : all)
        {
            if (r.Tile() != last_tile)
            {
                last_tile = r.Tile();
                base[last_tile] = total;
            }
            ++total;
        }
        polys.Resize(total);
        first.Resize(total + 1);
        for (const PolyRef r : all)
        {
            polys[Dense(r)] = r;
        }
        for (u32 i = 0; i < total; ++i)
        {
            first[i] = static_cast<u32>(crossings.Size());
            const Vector<PNeighbor> nb = PNeighbors(m, polys[i]);
            for (const PNeighbor& n : nb)
            {
                crossings.Push(n);
                from_poly.Push(i);
            }
        }
        first[total] = static_cast<u32>(crossings.Size());
    }

    f32 Cost(PolyRef start, PolyRef end, const Vec3& sp, const Vec3& ep) const
    {
        const u32 n = static_cast<u32>(crossings.Size());
        Vector<f32> dist;
        Vector<u8> done;
        dist.Resize(n);
        done.Resize(n);
        for (u32 i = 0; i < n; ++i)
        {
            dist[i] = 1.0e30f;
            done[i] = 0;
        }
        // Leaving the start polygon.
        const u32 s = Dense(start);
        for (u32 c = first[s]; c < first[s + 1]; ++c)
        {
            dist[c] = PDist(sp, crossings[c].cross);
        }
        f32 best = 1.0e30f;
        if (start == end)
        {
            return PDist(sp, ep);
        }
        for (;;)
        {
            u32 pick = n;
            for (u32 i = 0; i < n; ++i)
            {
                if (!done[i] && dist[i] < 1.0e29f && (pick == n || dist[i] < dist[pick]))
                {
                    pick = i;
                }
            }
            if (pick == n || dist[pick] >= best)
            {
                break;
            }
            done[pick] = 1;
            const PNeighbor& c = crossings[pick];
            const u32 v = Dense(c.next);
            if (c.next == end)
            {
                const f32 total = dist[pick] + PDist(c.cross, ep);
                best = total < best ? total : best;
            }
            for (u32 k = first[v]; k < first[v + 1]; ++k)
            {
                const f32 d = dist[pick] + PDist(c.cross, crossings[k].cross);
                if (d < dist[k])
                {
                    dist[k] = d;
                }
            }
        }
        return best;
    }
};

}  // namespace

TEST_CASE("NavPath: the cost of a route over a maze equals a Dijkstra reference on 1000 pairs", "[nav][path]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    const Vector<PolyRef> all = w.AllPolys();
    REQUIRE(all.Size() > 100);
    PReference ref;
    ref.Build(w.mesh, all);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    u32 seed = 99;
    const auto pick = [&seed, &all]()
    {
        seed = seed * 1664525u + 1013904223u;
        return all[(seed >> 8) % all.Size()];
    };
    u32 pairs = 0;
    u32 unreachable = 0;
    Vector<PolyRef> path;
    for (u32 si = 0; si < 25; ++si)
    {
        const PolyRef start = pick();
        for (u32 gi = 0; gi < 40; ++gi)
        {
            const PolyRef end = pick();
            const Vec3 sp = w.Centre(start);
            const Vec3 ep = w.Centre(end);
            f32 cost = 0.0f;
            const Status s = query.FindPath(start, end, sp, ep, filter, &path, &cost);
            ++pairs;
            if (!w.mesh.Connected(start, end))
            {
                CHECK(s == Status::PartialPath);
                CHECK(path.Size() > 0);
                ++unreachable;
                continue;
            }
            REQUIRE(s == Status::Ok);
            REQUIRE(path.Size() > 0);
            CHECK(path[0] == start);
            CHECK(path[path.Size() - 1] == end);
            for (u32 k = 0; k + 1 < path.Size(); ++k)
            {
                bool adjacent = false;
                for (const PNeighbor& n : PNeighbors(w.mesh, path[k]))
                {
                    adjacent = adjacent || n.next == path[k + 1];
                }
                REQUIRE(adjacent);
            }
            const f32 expected = ref.Cost(start, end, sp, ep);
            INFO("pair " << pairs);
            CHECK(Abs(cost - expected) <= 1.0e-3f * (1.0f + expected));
        }
    }
    CHECK(pairs == 1000);
    CHECK(pairs - unreachable > 200);  // the wall tops are islands, so many pairs have no route
}

TEST_CASE("NavPath: area costs steer a route around water", "[nav][path]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    AreaVolume water;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(6, 0, 0), Vec3(9, 4, 12)), kAreaWater, &water) == Status::Ok);
    w.volumes.Push(water);
    w.Bake(16.0f);
    const PolyRef start = w.NearestRef(2.0f, 4.0f);
    const PolyRef end = w.NearestRef(14.0f, 4.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Vector<PolyRef> cheap;
    Vector<PolyRef> costly;
    f32 cheap_cost = 0.0f;
    f32 costly_cost = 0.0f;
    Filter flat;
    REQUIRE(query.FindPath(start, end, Vec3(2, 1, 4), Vec3(14, 1, 4), flat, &cheap, &cheap_cost) == Status::Ok);
    Filter avoid;
    REQUIRE(avoid.SetAreaCost(kAreaWater, 50.0f) == Status::Ok);
    REQUIRE(query.FindPath(start, end, Vec3(2, 1, 4), Vec3(14, 1, 4), avoid, &costly, &costly_cost) == Status::Ok);
    const auto wet = [&w](const Vector<PolyRef>& p)
    {
        u32 n = 0;
        for (const PolyRef r : p)
        {
            AreaId a = 0;
            REQUIRE(w.mesh.PolyArea(r, &a) == Status::Ok);
            n += a == kAreaWater ? 1u : 0u;
        }
        return n;
    };
    CHECK(wet(cheap) > 0);
    CHECK(wet(costly) == 0);
    CHECK(costly.Size() > cheap.Size());
    CHECK(costly_cost > cheap_cost);
    // Cheaper than the straight line through the water at the high price: the detour is what the search chose.
    CHECK(costly_cost < 50.0f * 3.0f);
}

TEST_CASE("NavPath: a filter that excludes doors closes the route", "[nav][path]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Wall(7.75f, 0, 8.25f, 7);
    w.Wall(7.75f, 9, 8.25f, 16);
    AreaVolume door;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(7, 0, 7), Vec3(9, 4, 9)), kAreaDoor, &door) == Status::Ok);
    w.volumes.Push(door);
    w.Bake(16.0f);
    const PolyRef start = w.NearestRef(3.0f, 8.0f);
    const PolyRef end = w.NearestRef(13.0f, 8.0f);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Vector<PolyRef> path;
    f32 cost = 0.0f;
    Filter open;
    REQUIRE(query.FindPath(start, end, Vec3(3, 1, 8), Vec3(13, 1, 8), open, &path, &cost) == Status::Ok);
    Filter shut;
    shut.exclude_flags = kFlagDoor;
    const Status s = query.FindPath(start, end, Vec3(3, 1, 8), Vec3(13, 1, 8), shut, &path, &cost);
    CHECK(s == Status::PartialPath);
    REQUIRE(path.Size() > 0);
    // The partial route never enters a door polygon, and ends on the start side.
    for (const PolyRef r : path)
    {
        u16 flags = 0;
        REQUIRE(w.mesh.PolyFlags(r, &flags) == Status::Ok);
        CHECK((flags & kFlagDoor) == 0);
    }
    CHECK(w.Centre(path[path.Size() - 1]).x < 8.0f);
    // A filter that excludes the start or the end refuses.
    Filter none;
    none.exclude_flags = kAllFlags;
    CHECK(query.FindPath(start, end, Vec3(3, 1, 8), Vec3(13, 1, 8), none, &path, &cost) == Status::NotFound);
    CHECK(path.Size() == 0);
}

TEST_CASE("NavPath: equal routes resolve the same way on every run", "[nav][path]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Wall(7, 6, 9, 10);  // a pillar in the middle: two mirror routes around it
    w.Bake(16.0f);
    const PolyRef start = w.NearestRef(2.0f, 8.0f);
    const PolyRef end = w.NearestRef(14.0f, 8.0f);
    Vector<PolyRef> first;
    f32 first_cost = 0.0f;
    Filter filter;
    for (u32 run = 0; run < 12; ++run)
    {
        NavMeshQuery query(&w.mesh, 4096);  // a fresh query each time, and the same one reused
        query.SetBudget(100000);
        Vector<PolyRef> path;
        f32 cost = 0.0f;
        REQUIRE(query.FindPath(start, end, Vec3(2, 1, 8), Vec3(14, 1, 8), filter, &path, &cost) == Status::Ok);
        Vector<PolyRef> again;
        f32 again_cost = 0.0f;
        REQUIRE(query.FindPath(start, end, Vec3(2, 1, 8), Vec3(14, 1, 8), filter, &again, &again_cost) == Status::Ok);
        REQUIRE(path.Size() == again.Size());
        for (u32 i = 0; i < path.Size(); ++i)
        {
            REQUIRE(path[i] == again[i]);
        }
        CHECK(cost == again_cost);
        if (run == 0)
        {
            for (const PolyRef r : path)
            {
                first.Push(r);
            }
            first_cost = cost;
        }
        else
        {
            REQUIRE(path.Size() == first.Size());
            for (u32 i = 0; i < path.Size(); ++i)
            {
                REQUIRE(path[i] == first[i]);
            }
            CHECK(cost == first_cost);
        }
    }
}

TEST_CASE("NavPath: the budget stops a search with the best route so far", "[nav][path]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    const PolyRef start = w.NearestRef(1.5f, 1.5f);
    const PolyRef end = w.NearestRef(22.0f, 22.0f);
    Filter filter;
    NavMeshQuery query(&w.mesh, 4096);
    Vector<PolyRef> path;
    f32 cost = 0.0f;
    query.SetBudget(100000);
    const Status full = query.FindPath(start, end, Vec3(1.5f, 1, 1.5f), Vec3(22, 1, 22), filter, &path, &cost);
    REQUIRE((full == Status::Ok || full == Status::PartialPath));
    query.SetBudget(4);
    const Status cut = query.FindPath(start, end, Vec3(1.5f, 1, 1.5f), Vec3(22, 1, 22), filter, &path, &cost);
    CHECK(cut == Status::OutOfNodes);
    CHECK(path.Size() > 0);
    CHECK(path[0] == start);
    // A pool too small for the search says so too.
    NavMeshQuery tiny(&w.mesh, 3);
    tiny.SetBudget(100000);
    CHECK(tiny.FindPath(start, end, Vec3(1.5f, 1, 1.5f), Vec3(22, 1, 22), filter, &path, &cost) == Status::OutOfNodes);
    CHECK(path.Size() > 0);
    // Zero is taken as one expansion.
    query.SetBudget(0);
    CHECK(query.FindPath(start, end, Vec3(1.5f, 1, 1.5f), Vec3(22, 1, 22), filter, &path, &cost) == Status::OutOfNodes);
}

TEST_CASE("NavPath: refusals and the trivial route", "[nav][path]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    const PolyRef b = w.NearestRef(14.0f, 14.0f);
    NavMeshQuery query(&w.mesh, 256);
    Vector<PolyRef> path;
    f32 cost = -1.0f;
    Filter filter;
    // Same polygon: a one-polygon route with the straight cost.
    REQUIRE(query.FindPath(a, a, Vec3(2, 1, 2), Vec3(2, 1, 3), filter, &path, &cost) == Status::Ok);
    CHECK(path.Size() == 1);
    CHECK(Abs(cost - 1.0f) < 1.0e-4f);
    CHECK(query.FindPath(PolyRef(), b, Vec3(2, 1, 2), Vec3(2, 1, 3), filter, &path, &cost) == Status::Stale);
    CHECK(path.Size() == 0);
    CHECK(query.FindPath(a, b, Vec3(NAN, 1, 2), Vec3(2, 1, 3), filter, &path, &cost) == Status::InvalidParam);
    Filter other;
    other.agent_type = 1;
    CHECK(query.FindPath(a, b, Vec3(2, 1, 2), Vec3(14, 1, 14), other, &path, &cost) == Status::InvalidParam);
    // A disabled polygon is not entered, and not a valid start.
    u16 flags = 0;
    REQUIRE(w.mesh.PolyFlags(b, &flags) == Status::Ok);
    REQUIRE(w.mesh.SetPolyFlags(b, static_cast<u16>(flags | kFlagDisabled)) == Status::Ok);
    CHECK(query.FindPath(a, b, Vec3(2, 1, 2), Vec3(14, 1, 14), filter, &path, &cost) == Status::NotFound);
}

// vsebuild: soak
TEST_CASE("NavPath: bench, queries per second on a city-sized maze", "[nav][path][bench]")
{
    PathWorld w;
    PBuildMaze(&w, 11, 8);  // 48 by 48 m of rooms
    w.Bake(48.0f);
    const Vector<PolyRef> all = w.AllPolys();
    NavMeshQuery query(&w.mesh, 8192);
    query.SetBudget(100000);
    Filter filter;
    u32 seed = 5;
    Vector<PolyRef> path;
    u32 done = 0;
    u32 attempts = 0;
    const u64 begin = os::MonotonicTimeNanos();
    while (done < 2000 && attempts < 20000)
    {
        ++attempts;
        seed = seed * 1664525u + 1013904223u;
        const PolyRef a = all[(seed >> 8) % all.Size()];
        seed = seed * 1664525u + 1013904223u;
        const PolyRef b = all[(seed >> 8) % all.Size()];
        if (!w.mesh.Connected(a, b))
        {
            continue;
        }
        f32 cost = 0.0f;
        REQUIRE(query.FindPath(a, b, w.Centre(a), w.Centre(b), filter, &path, &cost) == Status::Ok);
        ++done;
    }
    const u64 ns = os::MonotonicTimeNanos() - begin;
    out::Print("nav path bench: %u polygons, %u queries in %.1f ms (%.0f queries/s)\n",
               static_cast<unsigned>(all.Size()), done, static_cast<double>(ns) / 1.0e6,
               static_cast<double>(done) * 1.0e9 / static_cast<double>(ns));
    CHECK(done == 2000);
}
