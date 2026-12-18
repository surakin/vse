// The loaded mesh: tiles linked on all sides in any order, point queries against a brute-force reference, references
// that go stale, connected components, and the node pool and open list of a query.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

struct MeshFixture
{
    TileGrid grid;
    TriangleSet set;
    TileBins bins;
    AgentType agent;
    Vector<TileMesh> tiles;

    // `walls` leaves a gap in the floor so there are two islands.
    explicit MeshFixture(bool ramp = false, bool gap = false, bool stairs = false)
    {
        TileGridDesc d;
        d.cell_size = 0.25f;
        d.cell_height = 0.1f;
        d.tile_cells = 32;
        d.border_cells = 4;
        agent.radius = 0.25f;
        agent.height = 1.0f;
        agent.max_climb = 0.4f;
        REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(16, 6, 16)), d, &grid) == Status::Ok);
        if (ramp)
        {
            // A slope along X from y = 0 at x = 0 to y = 2.4 at x = 16: 8.5 degrees.
            Quad(0, 0, 16, 16, 0.0f, 2.4f);
        }
        else if (stairs)
        {
            // Eight treads 2 m wide, each 0.2 m above the last (within the agent's climb).
            for (u32 i = 0; i < 8; ++i)
            {
                Quad(static_cast<f32>(i) * 2.0f, 0, static_cast<f32>(i + 1) * 2.0f, 16, 0.2f * static_cast<f32>(i),
                     0.2f * static_cast<f32>(i));
            }
        }
        else if (gap)
        {
            Quad(0, 0, 6, 16, 1.0f, 1.0f);
            Quad(10, 0, 16, 16, 1.0f, 1.0f);
        }
        else
        {
            Quad(0, 0, 16, 16, 1.0f, 1.0f);
        }
        REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
        for (u32 i = 0; i < grid.TileCount(); ++i)
        {
            TileMesh m;
            REQUIRE(BakeTileMesh(grid, grid.CoordOf(i), set, bins.Triangles(i), agent, Span<const AreaVolume>(),
                                 BakeOptions(), &m) == Status::Ok);
            tiles.Push(Move(m));
        }
    }

    void Quad(f32 x0, f32 z0, f32 x1, f32 z1, f32 y0, f32 y1)
    {
        const u32 i = set.Count();
        REQUIRE(set.Add(Vec3(x0, y0, z0), Vec3(x0, y0, z1), Vec3(x1, y1, z1), kAreaGround, 0, i) == Status::Ok);
        REQUIRE(set.Add(Vec3(x0, y0, z0), Vec3(x1, y1, z1), Vec3(x1, y1, z0), kAreaGround, 0, i + 1) == Status::Ok);
    }

    void Fill(NavMesh* mesh, const u32* order, u32 count) const
    {
        REQUIRE(mesh->Init(grid, Span<const AgentType>(&agent, 1)) == Status::Ok);
        for (u32 k = 0; k < count; ++k)
        {
            REQUIRE(mesh->AddTile(0, tiles[order[k]], nullptr) == Status::Ok);
        }
    }

    void FillAll(NavMesh* mesh) const
    {
        u32 order[64];
        const u32 n = static_cast<u32>(tiles.Size());
        for (u32 i = 0; i < n; ++i)
        {
            order[i] = i;
        }
        Fill(mesh, order, n);
    }
};

PolyRef MAnyPoly(const NavMesh& mesh, TileCoord coord)
{
    TileRef t;
    REQUIRE(mesh.TileRefAt(0, coord, &t) == Status::Ok);
    return mesh.MakePolyRef(t, 0);
}

}  // namespace

TEST_CASE("NavMesh: tiles link on every side, whatever order they were added in", "[nav][mesh]")
{
    MeshFixture f;
    REQUIRE(f.tiles.Size() == 4);
    NavMesh a;
    NavMesh b;
    NavMesh c;
    const u32 forward[4] = {0, 1, 2, 3};
    const u32 backward[4] = {3, 2, 1, 0};
    const u32 mixed[4] = {2, 0, 3, 1};
    f.Fill(&a, forward, 4);
    f.Fill(&b, backward, 4);
    f.Fill(&c, mixed, 4);
    CHECK(a.TileCount() == 4);
    CHECK(a.PolyCount() > 0);
    CHECK(a.LinkTableHash() == b.LinkTableHash());
    CHECK(a.LinkTableHash() == c.LinkTableHash());
    // Every tile has links to its neighbours: the floor is one piece.
    u32 links = 0;
    for (u32 i = 0; i < 4; ++i)
    {
        TileRef t;
        REQUIRE(a.TileRefAt(0, f.grid.CoordOf(i), &t) == Status::Ok);
        const NavTile* tile = a.Tile(t);
        REQUIRE(tile != nullptr);
        links += static_cast<u32>(tile->links.Size());
        CHECK(tile->links.Size() > 0);
    }
    CHECK(links > 0);
    const PolyRef p00 = MAnyPoly(a, TileCoord{0, 0});
    const PolyRef p11 = MAnyPoly(a, TileCoord{1, 1});
    CHECK(a.Connected(p00, p11));
    CHECK(a.ComponentOf(p00) == 1);
    // The labels are equal across orders too.
    CHECK(b.ComponentOf(MAnyPoly(b, TileCoord{0, 0})) == a.ComponentOf(p00));
    // Without the neighbour tiles the corner tile alone is not linked.
    NavMesh alone;
    const u32 one[1] = {0};
    f.Fill(&alone, one, 1);
    TileRef t0;
    REQUIRE(alone.TileRefAt(0, TileCoord{0, 0}, &t0) == Status::Ok);
    CHECK(alone.Tile(t0)->links.Size() == 0);
}

TEST_CASE("NavMesh: two islands are two components, and a disabled polygon joins nothing", "[nav][mesh]")
{
    MeshFixture f(false, true);
    NavMesh mesh;
    f.FillAll(&mesh);
    const PolyRef left = MAnyPoly(mesh, TileCoord{0, 0});
    PolyRef right;
    {
        TileRef t;
        REQUIRE(mesh.TileRefAt(0, TileCoord{1, 0}, &t) == Status::Ok);
        right = mesh.MakePolyRef(t, 0);
    }
    // Tile (0,0) holds x 0..8 (floor 0..6), tile (1,0) holds x 8..16 (floor 10..16): the gap separates them.
    CHECK_FALSE(mesh.Connected(left, right));
    CHECK(mesh.ComponentOf(left) != 0);
    CHECK(mesh.ComponentOf(right) != mesh.ComponentOf(left));
    NavMeshQuery q(&mesh, 64);
    bool reachable = true;
    REQUIRE(q.IsReachable(left, right, &reachable) == Status::Ok);
    CHECK_FALSE(reachable);
    REQUIRE(q.IsReachable(left, left, &reachable) == Status::Ok);
    CHECK(reachable);
    // Switching a polygon off splits it from its neighbours.
    NavMesh solid;
    MeshFixture g;
    g.FillAll(&solid);
    const PolyRef a = MAnyPoly(solid, TileCoord{0, 0});
    const PolyRef b = MAnyPoly(solid, TileCoord{1, 1});
    REQUIRE(solid.Connected(a, b));
    u16 flags = 0;
    REQUIRE(solid.PolyFlags(a, &flags) == Status::Ok);
    REQUIRE(solid.SetPolyFlags(a, static_cast<u16>(flags | kFlagDisabled)) == Status::Ok);
    CHECK_FALSE(solid.Connected(a, b));
    REQUIRE(solid.SetPolyFlags(a, flags) == Status::Ok);
    CHECK(solid.Connected(a, b));
}

TEST_CASE("NavMesh: a replaced or removed tile makes its references stale", "[nav][mesh]")
{
    MeshFixture f;
    NavMesh mesh;
    f.FillAll(&mesh);
    TileRef old_tile;
    REQUIRE(mesh.TileRefAt(0, TileCoord{0, 0}, &old_tile) == Status::Ok);
    const PolyRef old_poly = mesh.MakePolyRef(old_tile, 0);
    REQUIRE(mesh.IsValidPolyRef(old_poly));
    TileRef fresh;
    REQUIRE(mesh.AddTile(0, f.tiles[0], &fresh) == Status::Ok);
    CHECK(fresh != old_tile);
    CHECK_FALSE(mesh.IsValidTileRef(old_tile));
    CHECK_FALSE(mesh.IsValidPolyRef(old_poly));
    AreaId area = 0;
    CHECK(mesh.PolyArea(old_poly, &area) == Status::Stale);
    u16 flags = 0;
    CHECK(mesh.PolyFlags(old_poly, &flags) == Status::Stale);
    Vec3 c;
    CHECK(mesh.ClosestPointOnPoly(old_poly, Vec3(1, 1, 1), &c, nullptr) == Status::Stale);
    const PolyRef new_poly = mesh.MakePolyRef(fresh, 0);
    CHECK(mesh.PolyArea(new_poly, &area) == Status::Ok);
    CHECK(area == kAreaGround);
    // The neighbours' links now point at the new tile: they still connect.
    CHECK(mesh.Connected(new_poly, MAnyPoly(mesh, TileCoord{1, 1})));
    REQUIRE(mesh.RemoveTile(0, TileCoord{0, 0}) == Status::Ok);
    CHECK_FALSE(mesh.IsValidPolyRef(new_poly));
    CHECK(mesh.RemoveTile(0, TileCoord{0, 0}) == Status::NotFound);
    CHECK(mesh.RemoveTile(0, TileCoord{9, 9}) == Status::InvalidParam);
    CHECK(mesh.RemoveTile(3, TileCoord{0, 0}) == Status::InvalidParam);
    CHECK(mesh.TileCount() == 3);
    // Links into the removed tile are gone from its neighbours.
    TileRef t10;
    REQUIRE(mesh.TileRefAt(0, TileCoord{1, 0}, &t10) == Status::Ok);
    for (const NavLink& l : mesh.Tile(t10)->links)
    {
        CHECK(mesh.IsValidPolyRef(l.ref));
    }
    // A reference built from nothing is not valid.
    CHECK_FALSE(mesh.IsValidPolyRef(PolyRef()));
    CHECK(mesh.TileOf(PolyRef()) == nullptr);
}

TEST_CASE("NavMesh: heights follow a ramp and the nearest point is on it", "[nav][mesh]")
{
    MeshFixture f(true);
    NavMesh mesh;
    f.FillAll(&mesh);
    Filter filter;
    u32 checked = 0;
    for (f32 x = 1.0f; x < 15.0f; x += 0.7f)
    {
        for (f32 z = 1.0f; z < 15.0f; z += 1.3f)
        {
            const f32 truth = x * 0.15f;  // 2.4 / 16
            PolyRef ref;
            Vec3 point;
            REQUIRE(mesh.FindNearestPoly(Vec3(x, truth + 0.5f, z), Vec3(0.5f, 2.0f, 0.5f), filter, &ref, &point) ==
                    Status::Ok);
            CHECK(point.x == x);
            CHECK(point.z == z);
            CHECK(point.y > truth - 0.3f);
            CHECK(point.y < truth + 0.3f);
            f32 y = 0.0f;
            REQUIRE(mesh.PolyHeight(ref, Vec3(x, 0, z), &y) == Status::Ok);
            CHECK(y == point.y);
            ++checked;
        }
    }
    CHECK(checked > 50);
}

TEST_CASE("NavMesh: heights on a staircase are the heights of the treads", "[nav][mesh]")
{
    MeshFixture f(false, false, true);
    NavMesh mesh;
    f.FillAll(&mesh);
    Filter filter;
    u32 checked = 0;
    for (u32 step = 0; step < 8; ++step)
    {
        // The middle of a tread, away from the edges the surface is pulled in from.
        const f32 x = static_cast<f32>(step) * 2.0f + 1.0f;
        const f32 tread = 0.2f * static_cast<f32>(step);
        for (f32 z = 2.0f; z < 14.0f; z += 3.1f)
        {
            PolyRef ref;
            Vec3 point;
            REQUIRE(mesh.FindNearestPoly(Vec3(x, tread + 0.3f, z), Vec3(0.3f, 1.0f, 0.3f), filter, &ref, &point) ==
                    Status::Ok);
            CHECK(point.y > tread - 0.3f);  // the detail error is 0.25
            CHECK(point.y < tread + 0.3f);
            ++checked;
        }
    }
    CHECK(checked == 32);
}

TEST_CASE("NavMesh: the nearest polygon matches a brute-force search over every polygon", "[nav][mesh]")
{
    MeshFixture f(false, true);
    NavMesh mesh;
    f.FillAll(&mesh);
    Filter filter;
    u32 seed = 12345;
    const auto next = [&seed](f32 range)
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<f32>((seed >> 8) % 100000) / 100000.0f * range;
    };
    u32 found = 0;
    u32 missed = 0;
    for (u32 round = 0; round < 300; ++round)
    {
        const Vec3 center(next(18.0f) - 1.0f, next(2.0f), next(18.0f) - 1.0f);
        const Vec3 ext(0.5f + next(3.0f), 0.5f + next(1.5f), 0.5f + next(3.0f));
        // The reference: every polygon of every tile.
        bool any = false;
        f32 best_d = 0.0f;
        PolyRef best;
        for (u32 ti = 0; ti < f.grid.TileCount(); ++ti)
        {
            TileRef t;
            if (mesh.TileRefAt(0, f.grid.CoordOf(ti), &t) != Status::Ok)
            {
                continue;
            }
            for (u32 pi = 0; pi < mesh.Tile(t)->polys.Size(); ++pi)
            {
                const PolyRef ref = mesh.MakePolyRef(t, pi);
                Vec3 c;
                bool over = false;
                REQUIRE(mesh.ClosestPointOnPoly(ref, center, &c, &over) == Status::Ok);
                if (c.x < center.x - ext.x || c.x > center.x + ext.x || c.y < center.y - ext.y ||
                    c.y > center.y + ext.y || c.z < center.z - ext.z || c.z > center.z + ext.z)
                {
                    continue;
                }
                const f32 above = ((c.y - center.y) < 0.0f ? center.y - c.y : c.y - center.y) - f.agent.max_climb;
                const f32 d = over ? (above > 0.0f ? above * above : 0.0f)
                                   : (c.x - center.x) * (c.x - center.x) + (c.y - center.y) * (c.y - center.y) +
                                         (c.z - center.z) * (c.z - center.z);
                if (!any || d < best_d || (d == best_d && ref < best))
                {
                    any = true;
                    best_d = d;
                    best = ref;
                }
            }
        }
        PolyRef got;
        Vec3 point;
        const Status s = mesh.FindNearestPoly(center, ext, filter, &got, &point);
        if (!any)
        {
            CHECK(s == Status::NotFound);
            ++missed;
        }
        else
        {
            REQUIRE(s == Status::Ok);
            CHECK(got == best);
            ++found;
        }
    }
    CHECK(found > 30);
    CHECK(missed > 10);
}

TEST_CASE("NavMesh: a disabled polygon is not found, a tile of another size is refused, Init can reuse its grid",
          "[nav][mesh]")
{
    MeshFixture f;
    NavMesh mesh;
    f.FillAll(&mesh);
    Filter filter;
    PolyRef ref;
    Vec3 point;
    REQUIRE(mesh.FindNearestPoly(Vec3(2, 1, 2), Vec3(0.3f, 1, 0.3f), filter, &ref, &point) == Status::Ok);
    u16 flags = 0;
    REQUIRE(mesh.PolyFlags(ref, &flags) == Status::Ok);
    REQUIRE(mesh.SetPolyFlags(ref, static_cast<u16>(flags | kFlagDisabled)) == Status::Ok);
    PolyRef again;
    const Status s = mesh.FindNearestPoly(Vec3(2, 1, 2), Vec3(0.3f, 1, 0.3f), filter, &again, &point);
    CHECK((s == Status::NotFound || again != ref));
    // A tile baked on a bigger tile size.
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.1f;
    d.tile_cells = 64;
    d.border_cells = 4;
    TileGrid big;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(16, 6, 16)), d, &big) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(big, f.set, nullptr, &bins) == Status::Ok);
    TileMesh wide;
    REQUIRE(BakeTileMesh(big, TileCoord{0, 0}, f.set, bins.Triangles(0), f.agent, Span<const AreaVolume>(),
                         BakeOptions(), &wide) == Status::Ok);
    CHECK(mesh.AddTile(0, wide, nullptr) == Status::InvalidParam);
    CHECK(mesh.TileCount() == 4);
    // Re-initialising with the mesh's own grid empties it and keeps it usable.
    REQUIRE(mesh.Init(mesh.Grid(), Span<const AgentType>(&f.agent, 1)) == Status::Ok);
    CHECK(mesh.TileCount() == 0);
    CHECK(mesh.AddTile(0, f.tiles[0], nullptr) == Status::Ok);
}

TEST_CASE("NavMesh: bad arguments are refused and a filter can exclude everything", "[nav][mesh]")
{
    MeshFixture f;
    NavMesh mesh;
    f.FillAll(&mesh);
    Filter filter;
    PolyRef ref;
    Vec3 point;
    const Vec3 ok(4, 1, 4);
    CHECK(mesh.FindNearestPoly(ok, Vec3(1, 1, 1), filter, &ref, &point) == Status::Ok);
    CHECK(mesh.FindNearestPoly(Vec3(NAN, 1, 4), Vec3(1, 1, 1), filter, &ref, &point) == Status::InvalidParam);
    CHECK(mesh.FindNearestPoly(ok, Vec3(-1, 1, 1), filter, &ref, &point) == Status::InvalidParam);
    CHECK(mesh.FindNearestPoly(ok, Vec3(5000, 1, 1), filter, &ref, &point) == Status::InvalidParam);
    Filter bad_agent;
    bad_agent.agent_type = 5;
    CHECK(mesh.FindNearestPoly(ok, Vec3(1, 1, 1), bad_agent, &ref, &point) == Status::InvalidParam);
    Filter none;
    none.exclude_flags = kAllFlags;
    CHECK(mesh.FindNearestPoly(ok, Vec3(1, 1, 1), none, &ref, &point) == Status::NotFound);
    CHECK(mesh.FindNearestPoly(Vec3(500, 1, 500), Vec3(1, 1, 1), filter, &ref, &point) == Status::NotFound);
    CHECK(mesh.FindNearestPoly(Vec3(-500, 1, -500), Vec3(1, 1, 1), filter, &ref, &point) == Status::NotFound);
    // Too high above the floor for the box.
    CHECK(mesh.FindNearestPoly(Vec3(4, 9, 4), Vec3(1, 1, 1), filter, &ref, &point) == Status::NotFound);
    // A polygon height query away from the polygon is NotFound.
    REQUIRE(mesh.FindNearestPoly(ok, Vec3(1, 1, 1), filter, &ref, &point) == Status::Ok);
    f32 y = 0.0f;
    CHECK(mesh.PolyHeight(ref, Vec3(100, 0, 100), &y) == Status::NotFound);
    CHECK(mesh.PolyHeight(ref, Vec3(NAN, 0, 0), &y) == Status::InvalidParam);
    Vec3 closest;
    bool over = true;
    REQUIRE(mesh.ClosestPointOnPoly(ref, Vec3(100, 5, 100), &closest, &over) == Status::Ok);
    CHECK_FALSE(over);
    // Bad init.
    NavMesh empty;
    CHECK(empty.Init(f.grid, Span<const AgentType>()) == Status::InvalidParam);
    AgentType invalid;
    invalid.radius = -1.0f;
    CHECK(empty.Init(f.grid, Span<const AgentType>(&invalid, 1)) == Status::InvalidParam);
    CHECK(empty.AddTile(0, f.tiles[0], nullptr) == Status::InvalidParam);
    CHECK(mesh.AddTile(7, f.tiles[0], nullptr) == Status::InvalidParam);
}

TEST_CASE("NavMesh: a blob loads to the same mesh as the tiles it was written from", "[nav][mesh]")
{
    MeshFixture f;
    asset::TypeRegistry types;
    NavAgentEntry entry;
    entry.name[0] = 'a';
    entry.agent = f.agent;
    Vector<BakedTile> baked;
    for (u32 i = 0; i < f.tiles.Size(); ++i)
    {
        BakedTile b;
        b.agent = 0;
        REQUIRE(BakeTileMesh(f.grid, f.grid.CoordOf(i), f.set, f.bins.Triangles(i), f.agent, Span<const AreaVolume>(),
                             BakeOptions(), &b.mesh) == Status::Ok);
        baked.Push(Move(b));
    }
    Vector<byte> blob;
    REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(3), f.grid, Span<const NavAgentEntry>(&entry, 1),
                      Span<const BakedTile>(baked.Data(), baked.Size()), &blob) == Status::Ok);
    NavBlobView view;
    REQUIRE(view.Open(CopyShared(blob), types) == Status::Ok);
    NavMesh from_blob;
    REQUIRE(from_blob.LoadBlob(view) == Status::Ok);
    NavMesh direct;
    f.FillAll(&direct);
    CHECK(from_blob.TileCount() == direct.TileCount());
    CHECK(from_blob.PolyCount() == direct.PolyCount());
    CHECK(from_blob.LinkTableHash() == direct.LinkTableHash());
    CHECK(from_blob.AgentCount() == 1);
    Filter filter;
    PolyRef a;
    PolyRef b;
    Vec3 pa;
    Vec3 pb;
    REQUIRE(from_blob.FindNearestPoly(Vec3(5, 1, 5), Vec3(1, 1, 1), filter, &a, &pa) == Status::Ok);
    REQUIRE(direct.FindNearestPoly(Vec3(5, 1, 5), Vec3(1, 1, 1), filter, &b, &pb) == Status::Ok);
    CHECK(a == b);
    CHECK(pa.y == pb.y);
}

TEST_CASE("NavQuery: the node pool finds, fills and goes stale on reset", "[nav][query]")
{
    NodePool pool(3);
    PolyRef a;
    PolyRef b;
    PolyRef c;
    PolyRef d;
    REQUIRE(PolyRef::Make(1, 0, 0, &a) == Status::Ok);
    REQUIRE(PolyRef::Make(1, 0, 1, &b) == Status::Ok);
    REQUIRE(PolyRef::Make(1, 0, 2, &c) == Status::Ok);
    REQUIRE(PolyRef::Make(1, 0, 3, &d) == Status::Ok);
    const u32 na = pool.FindOrAdd(a, PolyRef());
    const u32 nb = pool.FindOrAdd(b, PolyRef());
    CHECK(na != nb);
    CHECK(pool.FindOrAdd(a, PolyRef()) == na);
    CHECK(pool.Find(a, PolyRef()) == na);
    CHECK(pool.Find(c, PolyRef()) == kNoNode);
    CHECK(pool.FindOrAdd(c, PolyRef()) != kNoNode);
    CHECK(pool.FindOrAdd(d, PolyRef()) == kNoNode);  // full
    CHECK(pool.Count() == 3);
    const NodeRef ref = pool.Ref(nb);
    u32 index = 0;
    REQUIRE(pool.Resolve(ref, &index) == Status::Ok);
    CHECK(index == nb);
    pool.Reset();
    CHECK(pool.Count() == 0);
    CHECK(pool.Find(a, PolyRef()) == kNoNode);
    CHECK(pool.Resolve(ref, &index) == Status::Stale);
    CHECK(pool.Resolve(NodeRef(), &index) == Status::Stale);
    CHECK(pool.FindOrAdd(d, PolyRef()) != kNoNode);
}

TEST_CASE("NavQuery: the open list pops by key, then by node index, and takes a changed key", "[nav][query]")
{
    NodePool pool(64);
    OpenList list(&pool);
    Vector<u32> nodes;
    for (u32 i = 0; i < 20; ++i)
    {
        PolyRef r;
        REQUIRE(PolyRef::Make(1, 0, i, &r) == Status::Ok);
        const u32 n = pool.FindOrAdd(r, PolyRef());
        pool.At(n).total = static_cast<f32>((i * 7) % 5);  // many ties
        nodes.Push(n);
    }
    // Push in a scrambled order.
    for (u32 i = 0; i < 20; ++i)
    {
        list.Push(nodes[(i * 7) % 20]);
    }
    CHECK(list.Count() == 20);
    f32 last_key = -1.0f;
    u32 last_index = 0;
    for (u32 i = 0; i < 20; ++i)
    {
        const u32 n = list.Pop();
        REQUIRE(n != kNoNode);
        const f32 key = pool.At(n).total;
        CHECK((key > last_key || (key == last_key && n > last_index)));
        last_key = key;
        last_index = n;
    }
    CHECK(list.Empty());
    CHECK(list.Pop() == kNoNode);
    // A node whose key drops moves to the front.
    for (u32 i = 0; i < 5; ++i)
    {
        pool.At(nodes[i]).total = 10.0f + static_cast<f32>(i);
        list.Push(nodes[i]);
    }
    pool.At(nodes[4]).total = 1.0f;
    list.Push(nodes[4]);
    CHECK(list.Count() == 5);
    CHECK(list.Pop() == nodes[4]);
    CHECK(list.Pop() == nodes[0]);
    // Clearing the list leaves its nodes free to be pushed again.
    list.Clear();
    CHECK(list.Empty());
    list.Push(nodes[1]);
    list.Push(nodes[2]);
    CHECK(list.Pop() == nodes[1]);
}

TEST_CASE("NavMesh: a tile baked on a grid of another tile size is refused", "[nav][mesh]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    // A small floor (every corner within 32 cells) on a grid of 64-cell tiles.
    PathWorld small;
    small.Quad(0, 0, 4, 4, 1.0f);
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.1f;
    d.tile_cells = 64;
    d.border_cells = 4;
    TileGrid big;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(16, 6, 16)), d, &big) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(big, small.set, nullptr, &bins) == Status::Ok);
    TileMesh m;
    REQUIRE(BakeTileMesh(big, big.CoordOf(0), small.set, bins.Triangles(0), w.agent, Span<const AreaVolume>(),
                         BakeOptions(), &m) == Status::Ok);
    REQUIRE(m.polys.PolyCount() > 0);
    CHECK(w.mesh.AddTile(0, m, nullptr) == Status::InvalidParam);
}
