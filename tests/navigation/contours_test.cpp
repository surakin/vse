// The contours of the regions: traced outlines, simplification within the error, joined holes, the shared edge
// between neighbours and between tiles.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "navigation/nav_contours.h"

using namespace vse;
using namespace vse::nav;

namespace
{

TileGrid KGrid(f32 size, u32 border = 0, u32 tile_cells = 0)
{
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.25f;
    d.tile_cells = tile_cells != 0 ? tile_cells : static_cast<u32>(size / 0.25f);
    d.border_cells = border;
    TileGrid grid;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(size, 8, size)), d, &grid) == Status::Ok);
    return grid;
}

void KQuad(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1, f32 y)
{
    const u32 i = set->Count();
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1), kAreaGround, 0, i) == Status::Ok);
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0), kAreaGround, 0, i + 1) == Status::Ok);
}

CompactHeightField KBuild(const TileGrid& grid, const TriangleSet& set, TileCoord tile = TileCoord{0, 0})
{
    SolidHeightField solid;
    REQUIRE(SolidHeightField::Create(grid, tile, AgentType(), kDefaultMaxSpans, &solid) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    REQUIRE(solid.Rasterize(set, bins.Triangles(static_cast<u32>(tile.z) * grid.TilesX() + static_cast<u32>(tile.x))) ==
            Status::Ok);
    CompactHeightField field;
    REQUIRE(CompactHeightField::Build(solid, &field) == Status::Ok);
    return field;
}

void KCut(CompactHeightField* field, f32 x0, f32 z0, f32 x1, f32 z1)
{
    AreaVolume v;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(x0, -10, z0), Vec3(x1, 20, z1)), kAreaNotWalkable, &v) == Status::Ok);
    field->PaintVolumes(Span<const AreaVolume>(&v, 1));
}

RegionField KRegions(const CompactHeightField& field, u32 border = 0, u32 min_cells = 8, u32 merge_cells = 20)
{
    RegionOptions options;
    options.border_cells = border;
    options.min_region_cells = min_cells;
    options.merge_region_cells = merge_cells;
    RegionField regions;
    REQUIRE(RegionField::Build(field, options, &regions) == Status::Ok);
    return regions;
}

ContourSet KContours(const CompactHeightField& field, const RegionField& regions, f32 error = 1.3f, u32 edge = 0)
{
    ContourOptions options;
    options.max_error = error;
    options.max_edge_cells = edge;
    ContourSet set;
    REQUIRE(ContourSet::Build(field, regions, options, &set) == Status::Ok);
    return set;
}

i64 KArea2(Span<const ContourVertex> v)
{
    i64 a = 0;
    for (usize i = 0, j = v.Size() - 1; i < v.Size(); j = i++)
    {
        a += static_cast<i64>(v[i].x) * v[j].z - static_cast<i64>(v[j].x) * v[i].z;
    }
    return a;
}

bool KHas(Span<const ContourVertex> v, i32 x, i32 z)
{
    for (const ContourVertex& p : v)
    {
        if (p.x == x && p.z == z)
        {
            return true;
        }
    }
    return false;
}

u32 KContourOf(const ContourSet& set, u16 region)
{
    for (u32 i = 0; i < set.ContourCount(); ++i)
    {
        if (set.At(i).region == region)
        {
            return i;
        }
    }
    return 0xFFFFFFFFu;
}

}  // namespace

TEST_CASE("ContourSet: an empty field has no contours", "[nav][contours]")
{
    CompactHeightField field;
    RegionField regions;
    REQUIRE(RegionField::Build(field, RegionOptions(), &regions) == Status::Ok);
    ContourSet set;
    REQUIRE(ContourSet::Build(field, regions, ContourOptions(), &set) == Status::Ok);
    CHECK(set.ContourCount() == 0);
    CHECK(set.Vertices(0).Size() == 0);
}

TEST_CASE("ContourSet: a square room is four corners, or more with the edge limit", "[nav][contours]")
{
    const TileGrid grid = KGrid(8.0f);
    TriangleSet set;
    KQuad(&set, 0, 0, 8, 8, 1.0f);
    const CompactHeightField field = KBuild(grid, set);
    const RegionField regions = KRegions(field);
    const ContourSet plain = KContours(field, regions);
    REQUIRE(plain.ContourCount() == 1);
    const Span<const ContourVertex> v = plain.Vertices(0);
    REQUIRE(v.Size() == 4);
    CHECK(KHas(v, 0, 0));
    CHECK(KHas(v, 32, 0));
    CHECK(KHas(v, 32, 32));
    CHECK(KHas(v, 0, 32));
    CHECK(KArea2(v) == 2 * 32 * 32);  // an outline winds the one way, a hole the other
    for (const ContourVertex& p : v)
    {
        CHECK(p.y == 5);  // the floor at 1 m with 0.25 m voxels
        CHECK((p.flags & kContourRegionMask) == 0);
    }
    CHECK(plain.At(0).region == 1);
    CHECK(plain.At(0).area == kAreaGround);
    // Edges of 32 cells against a limit of 12 split to 8: four to a side.
    const ContourSet cut = KContours(field, regions, 1.3f, 12);
    CHECK(cut.Vertices(0).Size() == 16);
    CHECK(KHas(cut.Vertices(0), 8, 0));
    CHECK(KHas(cut.Vertices(0), 16, 0));
}

TEST_CASE("ContourSet: an L is six corners and a diagonal edge stays within the error", "[nav][contours]")
{
    const TileGrid grid = KGrid(8.0f);
    TriangleSet set;
    KQuad(&set, 0, 0, 8, 4, 1.0f);
    KQuad(&set, 0, 4, 4, 8, 1.0f);
    const CompactHeightField field = KBuild(grid, set);
    const RegionField regions = KRegions(field);
    REQUIRE(regions.RegionCount() == 1);
    const ContourSet l = KContours(field, regions);
    REQUIRE(l.ContourCount() == 1);
    CHECK(l.Vertices(0).Size() == 6);
    CHECK(KHas(l.Vertices(0), 16, 16));  // the inner corner

    // A staircase edge of 1-cell steps: a loose error keeps the corners of the line, a tight one keeps the steps.
    TriangleSet stairs;
    for (u32 k = 0; k < 16; ++k)
    {
        KQuad(&stairs, 0, 0, static_cast<f32>(k + 1) * 0.25f, static_cast<f32>(16 - k) * 0.25f, 1.0f);
    }
    const CompactHeightField sfield = KBuild(grid, stairs);
    const RegionField sregions = KRegions(sfield);
    const ContourSet loose = KContours(sfield, sregions, 1.5f);
    const ContourSet tight = KContours(sfield, sregions, 0.0f);
    REQUIRE(loose.ContourCount() == 1);
    REQUIRE(tight.ContourCount() == 1);
    CHECK(loose.Vertices(0).Size() < tight.Vertices(0).Size());
    CHECK(loose.Vertices(0).Size() <= 8);
    CHECK(tight.Vertices(0).Size() >= 30);
}

TEST_CASE("ContourSet: a pillar off the middle of a room is a hole joined to the outline", "[nav][contours]")
{
    const TileGrid grid = KGrid(8.0f);
    TriangleSet set;
    KQuad(&set, 0, 0, 8, 8, 1.0f);
    CompactHeightField field = KBuild(grid, set);
    KCut(&field, 1.0f, 1.0f, 1.5f, 1.5f);
    const RegionField regions = KRegions(field, 0, 8, 100000);
    REQUIRE(regions.RegionCount() == 1);
    const ContourSet joined = KContours(field, regions);
    REQUIRE(joined.ContourCount() == 1);
    const Span<const ContourVertex> v = joined.Vertices(0);
    // Four corners outside, four of the pillar, and the two ends of the bridge each appear twice.
    CHECK(v.Size() == 4 + 4 + 1 + 1);
    CHECK(KHas(v, 4, 4));
    CHECK(KHas(v, 6, 6));
    // The joined loop winds as an outline and encloses the field minus the pillar.
    CHECK(KArea2(v) == 2 * (32 * 32 - 4));
}

TEST_CASE("ContourSet: small and large regions", "[nav][contours]")
{
    const TileGrid grid = KGrid(4.0f);
    TriangleSet set;
    KQuad(&set, 1, 1, 1.25f, 1.25f, 1.0f);  // one cell
    const CompactHeightField field = KBuild(grid, set);
    REQUIRE(field.WalkableCount() == 1);
    const RegionField regions = KRegions(field, 0, 0, 0);
    REQUIRE(regions.RegionCount() == 1);
    // The corners of a cell are within the error of the diagonal, so the loose outline falls below three corners.
    CHECK(KContours(field, regions).ContourCount() == 0);
    const ContourSet one = KContours(field, regions, 0.0f);
    REQUIRE(one.ContourCount() == 1);
    CHECK(one.Vertices(0).Size() == 4);
    CHECK(KArea2(one.Vertices(0)) == 2);
}

TEST_CASE("ContourSet: neighbouring regions share the vertices of their common edge", "[nav][contours]")
{
    const TileGrid grid = KGrid(12.0f);
    TriangleSet set;
    KQuad(&set, 0, 0, 12, 12, 1.0f);
    CompactHeightField field = KBuild(grid, set);
    KCut(&field, 5.75f, 0, 6.25f, 5.0f);
    KCut(&field, 5.75f, 7.0f, 6.25f, 12);
    const RegionField regions = KRegions(field);
    REQUIRE(regions.RegionCount() == 2);
    const ContourSet set2 = KContours(field, regions, 1.3f, 12);
    REQUIRE(set2.ContourCount() == 2);
    const Span<const ContourVertex> a = set2.Vertices(KContourOf(set2, 1));
    const Span<const ContourVertex> b = set2.Vertices(KContourOf(set2, 2));
    // Every vertex of one whose edge faces the other is a vertex of the other, with the edge end too.
    u32 shared = 0;
    for (usize i = 0; i < a.Size(); ++i)
    {
        if ((a[i].flags & kContourRegionMask) == 2)
        {
            const ContourVertex& e = a[(i + 1) % a.Size()];
            CHECK(KHas(b, a[i].x, a[i].z));
            CHECK(KHas(b, e.x, e.z));
            ++shared;
        }
    }
    for (usize i = 0; i < b.Size(); ++i)
    {
        if ((b[i].flags & kContourRegionMask) == 1)
        {
            const ContourVertex& e = b[(i + 1) % b.Size()];
            CHECK(KHas(a, b[i].x, b[i].z));
            CHECK(KHas(a, e.x, e.z));
        }
    }
    CHECK(shared >= 1);
}

TEST_CASE("ContourSet: regions beside a tile border meet the neighbour's with the same footprint corners",
          "[nav][contours]")
{
    // Two tiles of 8 m with a band of 4 cells, over a floor with a gap at z 3 to 4: the floor's ends on the line
    // between the tiles are the same corners from either side.
    const TileGrid grid = KGrid(16.0f, 4, 32);
    TriangleSet set;
    KQuad(&set, 0, 0, 16, 3, 1.0f);
    KQuad(&set, 0, 4, 16, 8, 1.0f);
    REQUIRE(grid.TilesX() == 2);
    const CompactHeightField fa = KBuild(grid, set, TileCoord{0, 0});
    const CompactHeightField fb = KBuild(grid, set, TileCoord{1, 0});
    const RegionField ra = KRegions(fa, 4);
    const RegionField rb = KRegions(fb, 4);
    const ContourSet ca = KContours(fa, ra);
    const ContourSet cb = KContours(fb, rb);
    REQUIRE(ca.ContourCount() >= 2);
    REQUIRE(cb.ContourCount() >= 2);
    // The line x = 8 m is column 36 of the first field (4 cells of band, 32 of tile) and column 4 of the second.
    auto line = [](const ContourSet& s, i32 x)
    {
        Vector<i32> zs;
        for (u32 c = 0; c < s.ContourCount(); ++c)
        {
            for (const ContourVertex& v : s.Vertices(c))
            {
                if (v.x == x)
                {
                    bool seen = false;
                    for (i32 z : zs)
                    {
                        seen = seen || z == v.z;
                    }
                    if (!seen)
                    {
                        zs.Push(v.z);
                    }
                }
            }
        }
        return zs;
    };
    const Vector<i32> za = line(ca, 36);
    const Vector<i32> zb = line(cb, 4);
    REQUIRE(za.Size() == zb.Size());
    for (i32 z : za)
    {
        bool found = false;
        for (i32 w : zb)
        {
            found = found || w == z;
        }
        CHECK(found);
    }
    // The floor's four ends on the line (rows 12 and 16 round the gap, 4 and 36 the outer rows) are among them.
    for (const i32 z : {4 + 0, 4 + 12, 4 + 16, 4 + 32})
    {
        bool found = false;
        for (i32 w : za)
        {
            found = found || w == z;
        }
        CHECK(found);
    }
}

TEST_CASE("ContourSet: the same regions give the same contours", "[nav][contours]")
{
    const TileGrid grid = KGrid(16.0f);
    TriangleSet set;
    KQuad(&set, 0, 0, 16, 16, 1.0f);
    CompactHeightField field = KBuild(grid, set);
    KCut(&field, 2, 2, 3, 14);
    KCut(&field, 8, 0, 9, 9);
    const RegionField regions = KRegions(field);
    const ContourSet a = KContours(field, regions, 1.3f, 12);
    const ContourSet b = KContours(field, regions, 1.3f, 12);
    REQUIRE(a.ContourCount() == b.ContourCount());
    REQUIRE(a.VertexCount() == b.VertexCount());
    for (u32 c = 0; c < a.ContourCount(); ++c)
    {
        REQUIRE(a.At(c).region == b.At(c).region);
        const Span<const ContourVertex> va = a.Vertices(c);
        const Span<const ContourVertex> vb = b.Vertices(c);
        REQUIRE(va.Size() == vb.Size());
        for (usize k = 0; k < va.Size(); ++k)
        {
            REQUIRE(va[k].x == vb[k].x);
            REQUIRE(va[k].y == vb[k].y);
            REQUIRE(va[k].z == vb[k].z);
            REQUIRE(va[k].flags == vb[k].flags);
        }
    }
}

TEST_CASE("ContourSet: bad input is refused", "[nav][contours]")
{
    const TileGrid grid = KGrid(4.0f);
    TriangleSet set;
    KQuad(&set, 0, 0, 4, 4, 1.0f);
    const CompactHeightField field = KBuild(grid, set);
    const RegionField regions = KRegions(field);
    ContourOptions bad;
    bad.max_error = -1.0f;
    ContourSet out;
    CHECK(ContourSet::Build(field, regions, bad, &out) == Status::InvalidParam);
    bad.max_error = 100.0f;
    CHECK(ContourSet::Build(field, regions, bad, &out) == Status::InvalidParam);
    const TileGrid other = KGrid(8.0f);
    TriangleSet big;
    KQuad(&big, 0, 0, 8, 8, 1.0f);
    const CompactHeightField bigfield = KBuild(other, big);
    CHECK(ContourSet::Build(bigfield, regions, ContourOptions(), &out) == Status::InvalidParam);
    CHECK(out.ContourCount() == 0);
}

TEST_CASE("ContourSet: contours cover exactly the cells of the regions, whatever the obstacles", "[nav][contours]")
{
    // Random one-to-three-cell obstacles in a floor, with the tightest settings: the signed areas of the loops add up
    // to the cells of the regions, so neighbouring regions leave no gap and no overlap, also where an obstacle touches
    // the edge between two regions at a corner.
    const TileGrid grid = KGrid(16.0f);
    TriangleSet set;
    KQuad(&set, 0, 0, 16, 16, 1.0f);
    const CompactHeightField base = KBuild(grid, set);
    u32 seed = 12345;
    auto next = [&seed](u32 n)
    {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % n;
    };
    for (u32 round = 0; round < 120; ++round)
    {
        CompactHeightField field = KBuild(grid, set);
        const u32 cuts = 100 + next(250);
        for (u32 c = 0; c < cuts; ++c)
        {
            const f32 x = static_cast<f32>(next(62)) * 0.25f;
            const f32 z = static_cast<f32>(next(62)) * 0.25f;
            KCut(&field, x, z, x + 0.25f * static_cast<f32>(1 + next(3)), z + 0.25f * static_cast<f32>(1 + next(2)));
        }
        const RegionField regions = KRegions(field, 0, 0, 20);
        ContourOptions options;
        options.max_error = 0.0f;
        options.max_edge_cells = 0;
        ContourSet contours;
        REQUIRE(ContourSet::Build(field, regions, options, &contours) == Status::Ok);
        i64 area = 0;
        for (u32 c = 0; c < contours.ContourCount(); ++c)
        {
            REQUIRE(contours.Vertices(c).Size() >= 3);
            area += KArea2(contours.Vertices(c));
        }
        i64 cells = 0;
        for (u32 r = 1; r <= regions.RegionCount(); ++r)
        {
            cells += regions.CellCount(static_cast<u16>(r));
        }
        REQUIRE(area == 2 * cells);
    }
    CHECK(base.WalkableCount() == 64 * 64);
}
