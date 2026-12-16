// The polygon mesh and the detail mesh of a tile: convex polygons, neighbours, portals on the tile border, areas that
// add up, detail that follows a step in the ground, and the whole bake equal on every run.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_grid2d.h"

using namespace vse;
using namespace vse::nav;
using vse::nav::grid2d::Left;

namespace
{

TileGrid PGrid(f32 size, u32 border, u32 tile_cells)
{
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.25f;
    d.tile_cells = tile_cells;
    d.border_cells = border;
    TileGrid grid;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(size, 8, size)), d, &grid) == Status::Ok);
    return grid;
}

void PQuad(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1, f32 y)
{
    const u32 i = set->Count();
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1), kAreaGround, 0, i) == Status::Ok);
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0), kAreaGround, 0, i + 1) == Status::Ok);
}

// The stages by hand, without erosion, so that the polygons can be compared with the regions exactly.
struct Stages
{
    CompactHeightField compact;
    RegionField regions;
    ContourSet contours;
    PolyMesh mesh;
};

void PRun(const TileGrid& grid, const TriangleSet& set, TileCoord tile, Stages* st, u32 max_verts = 6, f32 error = 0.0f,
          u32 edge = 0, bool cut = false, u32 merge = 100000)
{
    SolidHeightField solid;
    REQUIRE(SolidHeightField::Create(grid, tile, AgentType(), kDefaultMaxSpans, &solid) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    REQUIRE(solid.Rasterize(set, bins.Triangles(grid.IndexOf(tile))) == Status::Ok);
    REQUIRE(CompactHeightField::Build(solid, &st->compact) == Status::Ok);
    if (cut)
    {
        AreaVolume v;
        REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(2, -10, 2), Vec3(3, 20, 3)), kAreaNotWalkable, &v) == Status::Ok);
        st->compact.PaintVolumes(Span<const AreaVolume>(&v, 1));
    }
    RegionOptions ro;
    ro.border_cells = grid.Desc().border_cells;
    ro.merge_region_cells = merge;
    REQUIRE(RegionField::Build(st->compact, ro, &st->regions) == Status::Ok);
    ContourOptions co;
    co.max_error = error;
    co.max_edge_cells = edge;
    REQUIRE(ContourSet::Build(st->compact, st->regions, co, &st->contours) == Status::Ok);
    REQUIRE(PolyMesh::Build(st->contours, st->compact, grid.Desc().border_cells, max_verts, &st->mesh) == Status::Ok);
}

i64 PArea2(const PolyMesh& m, const MeshPoly& p)
{
    i64 a = 0;
    for (u32 i = 0, j = p.count - 1; i < p.count; j = i++)
    {
        const PolyVertex& vi = m.Vertex(p.verts[i]);
        const PolyVertex& vj = m.Vertex(p.verts[j]);
        a += static_cast<i64>(vi.x) * vj.z - static_cast<i64>(vj.x) * vi.z;
    }
    return a;
}

// Every polygon turns the same way at every corner, and has an area.
void PConvex(const PolyMesh& m)
{
    for (u32 q = 0; q < m.PolyCount(); ++q)
    {
        const MeshPoly& p = m.At(q);
        REQUIRE(p.count >= 3);
        REQUIRE(p.count <= kMaxPolyVerts);
        REQUIRE(PArea2(m, p) > 0);
        for (u32 i = 0; i < p.count; ++i)
        {
            const PolyVertex& a = m.Vertex(p.verts[i]);
            const PolyVertex& b = m.Vertex(p.verts[(i + 1) % p.count]);
            const PolyVertex& c = m.Vertex(p.verts[(i + 2) % p.count]);
            REQUIRE(Left(a, b, c));
        }
    }
}

// A lists B across an edge exactly when B lists A across the same two corners.
void PSymmetric(const PolyMesh& m)
{
    for (u32 q = 0; q < m.PolyCount(); ++q)
    {
        const MeshPoly& p = m.At(q);
        for (u32 e = 0; e < p.count; ++e)
        {
            const u16 n = p.neighbors[e];
            if (n == kNoNeighbor || (n & kPortalFlag) != 0)
            {
                continue;
            }
            REQUIRE(n < m.PolyCount());
            const MeshPoly& o = m.At(n);
            bool back = false;
            for (u32 f = 0; f < o.count; ++f)
            {
                if (o.neighbors[f] == q && o.verts[f] == p.verts[(e + 1) % p.count] &&
                    o.verts[(f + 1) % o.count] == p.verts[e])
                {
                    back = true;
                }
            }
            REQUIRE(back);
        }
    }
}

i64 PTotalArea2(const PolyMesh& m)
{
    i64 total = 0;
    for (u32 q = 0; q < m.PolyCount(); ++q)
    {
        total += PArea2(m, m.At(q));
    }
    return total;
}

i64 PContourArea2(const ContourSet& c)
{
    i64 total = 0;
    for (u32 i = 0; i < c.ContourCount(); ++i)
    {
        const Span<const ContourVertex> v = c.Vertices(i);
        for (usize a = 0, b = v.Size() - 1; a < v.Size(); b = a++)
        {
            total += static_cast<i64>(v[a].x) * v[b].z - static_cast<i64>(v[b].x) * v[a].z;
        }
    }
    return total;
}

}  // namespace

TEST_CASE("PolyMesh: a square room is one quad", "[nav][polymesh]")
{
    const TileGrid grid = PGrid(8.0f, 0, 32);
    TriangleSet set;
    PQuad(&set, 0, 0, 8, 8, 1.0f);
    Stages st;
    PRun(grid, set, TileCoord{0, 0}, &st);
    REQUIRE(st.mesh.PolyCount() == 1);
    CHECK(st.mesh.At(0).count == 4);
    CHECK(st.mesh.At(0).area == kAreaGround);
    CHECK(st.mesh.At(0).flags == kFlagWalk);
    CHECK(st.mesh.VertexCount() == 4);
    CHECK(st.mesh.TileCellsX() == 32);
    CHECK(PArea2(st.mesh, st.mesh.At(0)) == 2 * 32 * 32);
    // Every edge lies on the tile's border: four portals, one a side.
    u32 sides = 0;
    for (u32 e = 0; e < 4; ++e)
    {
        const u16 n = st.mesh.At(0).neighbors[e];
        REQUIRE((n & kPortalFlag) != 0);
        sides |= 1u << (n & 3u);
    }
    CHECK(sides == 0xF);
    // With only triangles allowed the same square is two.
    Stages tri;
    PRun(grid, set, TileCoord{0, 0}, &tri, 3);
    CHECK(tri.mesh.PolyCount() == 2);
    CHECK(tri.mesh.At(0).neighbors[0] != kNoNeighbor);
    PSymmetric(tri.mesh);
}

TEST_CASE("PolyMesh: levels with holes, notches and several regions give convex polygons that cover the outlines",
          "[nav][polymesh]")
{
    const TileGrid grid = PGrid(12.0f, 0, 48);
    for (const u32 level : {0u, 1u, 2u, 3u})
    {
        TriangleSet set;
        bool cut = false;
        if (level == 0)  // an L
        {
            PQuad(&set, 0, 0, 12, 6, 1.0f);
            PQuad(&set, 0, 6, 6, 12, 1.0f);
        }
        else if (level == 1)  // a pillar hole
        {
            PQuad(&set, 0, 0, 12, 12, 1.0f);
            cut = true;
        }
        else if (level == 2)  // two rooms joined by a doorway
        {
            PQuad(&set, 0, 0, 5, 12, 1.0f);
            PQuad(&set, 7, 0, 12, 12, 1.0f);
            PQuad(&set, 5, 5, 7, 7, 1.0f);
        }
        else  // a ring of floor round an empty middle
        {
            PQuad(&set, 0, 0, 12, 4, 1.0f);
            PQuad(&set, 0, 8, 12, 12, 1.0f);
            PQuad(&set, 0, 4, 4, 8, 1.0f);
            PQuad(&set, 8, 4, 12, 8, 1.0f);
        }
        for (const u32 verts : {3u, 4u, 6u})
        {
            Stages st;
            PRun(grid, set, TileCoord{0, 0}, &st, verts, 0.0f, 0, cut);
            REQUIRE(st.mesh.PolyCount() > 0);
            PConvex(st.mesh);
            PSymmetric(st.mesh);
            for (u32 q = 0; q < st.mesh.PolyCount(); ++q)
            {
                REQUIRE(st.mesh.At(q).count <= verts);
            }
            // The polygons cut the outlines exactly: same area.
            REQUIRE(PTotalArea2(st.mesh) == PContourArea2(st.contours));
        }
    }
}

TEST_CASE("PolyMesh: polygons of neighbouring regions meet across their shared edge", "[nav][polymesh]")
{
    const TileGrid grid = PGrid(12.0f, 0, 48);
    TriangleSet set;
    PQuad(&set, 0, 0, 5, 12, 1.0f);
    PQuad(&set, 7, 0, 12, 12, 1.0f);
    PQuad(&set, 5, 5, 7, 7, 1.0f);
    Stages st;
    PRun(grid, set, TileCoord{0, 0}, &st, 6, 0.0f, 0, false, 20);
    REQUIRE(st.regions.RegionCount() == 2);
    bool across = false;
    for (u32 q = 0; q < st.mesh.PolyCount(); ++q)
    {
        const MeshPoly& p = st.mesh.At(q);
        for (u32 e = 0; e < p.count; ++e)
        {
            const u16 n = p.neighbors[e];
            if (n != kNoNeighbor && (n & kPortalFlag) == 0 && st.mesh.At(n).region != p.region)
            {
                across = true;
            }
        }
    }
    CHECK(across);
}

TEST_CASE("PolyMesh: a tile's edge is a portal on the side the next tile lies", "[nav][polymesh]")
{
    const TileGrid grid = PGrid(16.0f, 4, 32);
    TriangleSet set;
    PQuad(&set, 0, 0, 16, 8, 1.0f);
    REQUIRE(grid.TilesX() == 2);
    Stages a;
    Stages b;
    PRun(grid, set, TileCoord{0, 0}, &a);
    PRun(grid, set, TileCoord{1, 0}, &b);
    auto portals = [](const PolyMesh& m, u32 side)
    {
        u32 n = 0;
        for (u32 q = 0; q < m.PolyCount(); ++q)
        {
            for (u32 e = 0; e < m.At(q).count; ++e)
            {
                n += m.At(q).neighbors[e] == (kPortalFlag | side) ? 1u : 0u;
            }
        }
        return n;
    };
    CHECK(portals(a.mesh, 2) >= 1);  // +X towards the second tile
    CHECK(portals(b.mesh, 0) >= 1);  // -X back
    CHECK(portals(a.mesh, 0) >= 1);  // the first tile's own low edge is the world's edge: still a border edge
    // A portal's two corners lie on the tile's border line.
    for (u32 q = 0; q < a.mesh.PolyCount(); ++q)
    {
        const MeshPoly& p = a.mesh.At(q);
        for (u32 e = 0; e < p.count; ++e)
        {
            if (p.neighbors[e] == (kPortalFlag | 2))
            {
                CHECK(a.mesh.Vertex(p.verts[e]).x == a.mesh.TileCellsX());
                CHECK(a.mesh.Vertex(p.verts[(e + 1) % p.count]).x == a.mesh.TileCellsX());
            }
        }
    }
}

TEST_CASE("PolyMesh: bad parameters are refused", "[nav][polymesh]")
{
    const TileGrid grid = PGrid(4.0f, 0, 16);
    TriangleSet set;
    PQuad(&set, 0, 0, 4, 4, 1.0f);
    Stages st;
    PRun(grid, set, TileCoord{0, 0}, &st);
    PolyMesh out;
    CHECK(PolyMesh::Build(st.contours, st.compact, 0, 2, &out) == Status::InvalidParam);
    CHECK(PolyMesh::Build(st.contours, st.compact, 0, 7, &out) == Status::InvalidParam);
    CHECK(PolyMesh::Build(st.contours, st.compact, 8, 6, &out) == Status::InvalidParam);
    CHECK(PolyMesh::Build(st.contours, st.compact, 0x80000000u, 6, &out) == Status::InvalidParam);  // 2 * it wraps
    CHECK(st.mesh.IncompleteContours() == 0);
    CHECK(out.PolyCount() == 0);
}

TEST_CASE("DetailMesh: flat ground adds nothing and a step in the ground is followed", "[nav][detail]")
{
    const TileGrid grid = PGrid(8.0f, 0, 32);
    TriangleSet flat;
    PQuad(&flat, 0, 0, 8, 8, 1.0f);
    TriangleSet bump;
    PQuad(&bump, 0, 0, 8, 8, 1.0f);
    PQuad(&bump, 3, 3, 5, 5, 1.5f);  // a plateau 0.5 m high, within the climb: the same region
    DetailOptions options;
    options.sample_distance = 2;
    options.max_error = 0.1f;
    {
        Stages st;
        PRun(grid, flat, TileCoord{0, 0}, &st);
        DetailMesh detail;
        REQUIRE(DetailMesh::Build(st.mesh, st.compact, st.regions, 0, options, &detail) == Status::Ok);
        REQUIRE(detail.PolyCount() == st.mesh.PolyCount());
        for (u32 q = 0; q < detail.PolyCount(); ++q)
        {
            CHECK(detail.Vertices(q).Size() == st.mesh.At(q).count);
        }
        f32 y = 0.0f;
        REQUIRE(detail.HeightAt(0, 4.0f, 4.0f, &y));
        CHECK(y == 1.25f);  // the floor at 1 m: its top is voxel 5 of 0.25 m
    }
    {
        Stages st;
        PRun(grid, bump, TileCoord{0, 0}, &st);
        REQUIRE(st.regions.RegionCount() == 1);
        DetailMesh detail;
        REQUIRE(DetailMesh::Build(st.mesh, st.compact, st.regions, 0, options, &detail) == Status::Ok);
        REQUIRE(detail.PolyCount() == 1);
        CHECK(detail.Vertices(0).Size() > st.mesh.At(0).count);
        f32 on = 0.0f;
        f32 off = 0.0f;
        REQUIRE(detail.HeightAt(0, 4.125f, 4.125f, &on));
        REQUIRE(detail.HeightAt(0, 1.125f, 1.125f, &off));
        CHECK(Abs(on - 1.75f) <= 0.1f + 0.0001f);  // the plateau's top at 1.5 m is voxel 7
        CHECK(Abs(off - 1.25f) <= 0.1f + 0.0001f);
        // The detail's edge along the polygon stays straight between its corners.
        f32 edge = 0.0f;
        REQUIRE(detail.HeightAt(0, 4.0f, 0.0f, &edge));
        CHECK(edge == 1.25f);
        f32 out = 0.0f;
        CHECK(!detail.HeightAt(0, 20.0f, 20.0f, &out));
        CHECK(!detail.HeightAt(5, 1.0f, 1.0f, &out));
    }
    // Bad options.
    Stages st;
    PRun(grid, flat, TileCoord{0, 0}, &st);
    DetailMesh detail;
    DetailOptions bad;
    bad.sample_distance = 0;
    CHECK(DetailMesh::Build(st.mesh, st.compact, st.regions, 0, bad, &detail) == Status::InvalidParam);
    bad.sample_distance = 6;
    bad.max_error = -1.0f;
    CHECK(DetailMesh::Build(st.mesh, st.compact, st.regions, 0, bad, &detail) == Status::InvalidParam);
    CHECK(DetailMesh::Build(st.mesh, st.compact, st.regions, 3, DetailOptions(), &detail) == Status::InvalidParam);
    CHECK(DetailMesh::Build(st.mesh, st.compact, st.regions, 0x80000000u, DetailOptions(), &detail) ==
          Status::InvalidParam);
}

TEST_CASE("BakeTileMesh: a tile bakes to the same polygons every time, and an empty tile bakes to nothing",
          "[nav][polymesh]")
{
    const TileGrid grid = PGrid(16.0f, 4, 32);
    TriangleSet set;
    PQuad(&set, 0, 0, 16, 16, 1.0f);
    PQuad(&set, 6, 2, 8, 14, 3.0f);  // a ledge too high to climb: a wall of its own
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    BakeOptions options;
    for (const u32 index : {0u, 1u})
    {
        const TileCoord tile{static_cast<i32>(index), 0};
        TileMesh a;
        TileMesh b;
        REQUIRE(BakeTileMesh(grid, tile, set, bins.Triangles(index), AgentType(), Span<const AreaVolume>(), options,
                             &a) == Status::Ok);
        REQUIRE(BakeTileMesh(grid, tile, set, bins.Triangles(index), AgentType(), Span<const AreaVolume>(), options,
                             &b) == Status::Ok);
        REQUIRE(a.polys.PolyCount() > 0);
        REQUIRE(a.polys.PolyCount() == b.polys.PolyCount());
        REQUIRE(a.polys.VertexCount() == b.polys.VertexCount());
        for (u32 q = 0; q < a.polys.PolyCount(); ++q)
        {
            for (u32 e = 0; e < a.polys.At(q).count; ++e)
            {
                REQUIRE(a.polys.At(q).verts[e] == b.polys.At(q).verts[e]);
                REQUIRE(a.polys.At(q).neighbors[e] == b.polys.At(q).neighbors[e]);
            }
            REQUIRE(a.detail.Vertices(q).Size() == b.detail.Vertices(q).Size());
        }
        PConvex(a.polys);
        PSymmetric(a.polys);
    }
    // No triangles: nothing to walk on.
    TileMesh none;
    REQUIRE(BakeTileMesh(grid, TileCoord{1, 1}, set, Span<const u32>(), AgentType(), Span<const AreaVolume>(), options,
                         &none) == Status::Ok);
    CHECK(none.polys.PolyCount() == 0);
    CHECK(none.detail.PolyCount() == 0);
}
