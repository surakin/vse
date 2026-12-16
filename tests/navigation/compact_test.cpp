// The compact height field (Phase 30 Day 545): packing and links, erosion by the radius, the border distances against
// a hand-computed table, painted volumes and the median filter.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/limits.h"
#include "navigation/nav_compact.h"

using namespace vse;
using namespace vse::nav;

namespace
{

// Cells of 0.25 m: the 0.5 m radius is 2 cells, the climb of 0.9 m is 3 voxels and the 2 m agent is 8.
TileGrid CGrid(f32 size, u32 cells)
{
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.25f;
    d.tile_cells = cells;
    d.border_cells = 0;
    TileGrid grid;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(size, 8, size)), d, &grid) == Status::Ok);
    return grid;
}

void CFloor(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1, f32 y, bool up = true)
{
    const u32 i = set->Count();
    if (up)
    {
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1), kAreaGround, 0, i) == Status::Ok);
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0), kAreaGround, 0, i + 1) == Status::Ok);
    }
    else
    {
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x0, y, z1), kAreaGround, 0, i) == Status::Ok);
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z0), Vec3(x1, y, z1), kAreaGround, 0, i + 1) == Status::Ok);
    }
}

// The compact field of a level in one tile, with the ledge and headroom filters of the solid stage applied or not.
CompactHeightField CBuild(const TileGrid& grid, const TriangleSet& set, bool filter)
{
    SolidHeightField solid;
    REQUIRE(SolidHeightField::Create(grid, TileCoord{0, 0}, AgentType(), kDefaultMaxSpans, &solid) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    REQUIRE(solid.Rasterize(set, bins.Triangles(0)) == Status::Ok);
    if (filter)
    {
        solid.FilterLowHangingObstacles();
        solid.FilterLedges();
        solid.FilterLowHeadroom();
    }
    CompactHeightField field;
    REQUIRE(CompactHeightField::Build(solid, &field) == Status::Ok);
    return field;
}

AreaId CArea(const CompactHeightField& f, u32 x, u32 z)
{
    return f.At(f.First(x, z)).area;
}

}  // namespace

TEST_CASE("CompactHeightField: walkable spans are packed by column and linked within the climb", "[nav][compact]")
{
    const TileGrid grid = CGrid(4.0f, 16);
    TriangleSet set;
    CFloor(&set, 0, 0, 2, 4, 1.0f);  // columns 0 to 7
    CFloor(&set, 2, 0, 4, 4, 1.5f);  // columns 8 to 15, two voxels up: within the climb of three
    CompactHeightField field = CBuild(grid, set, false);
    CHECK(field.Width() == 16);
    CHECK(field.SpanCount() == 256);
    CHECK(field.WalkableCount() == 256);
    CHECK(field.Count(3, 3) == 1);
    CHECK(field.At(field.First(3, 3)).y == 5);  // the floor at 1 m fills voxel 4, its top is at 5
    CHECK(field.At(field.First(9, 3)).y == 7);
    CHECK(field.At(field.First(9, 3)).height > 60000);  // nothing above
    // Interior links go both ways, the edge of the field has none.
    const u32 a = field.First(7, 5);
    const u32 b = field.First(8, 5);
    CHECK(field.Neighbor(7, 5, a, 2) == b);
    CHECK(field.Neighbor(8, 5, b, 0) == a);
    CHECK(field.Neighbor(0, 5, field.First(0, 5), 0) == kNoSpan);
    CHECK(field.Neighbor(5, 15, field.First(5, 15), 1) == kNoSpan);
    CHECK(field.Position(0, 0, field.First(0, 0)).x == 0.125f);
    CHECK(field.Position(0, 0, field.First(0, 0)).y == 1.25f);
}

TEST_CASE("CompactHeightField: a step over the climb and a low ceiling cut the link", "[nav][compact]")
{
    const TileGrid grid = CGrid(4.0f, 16);
    TriangleSet set;
    CFloor(&set, 0, 0, 2, 4, 1.0f);
    CFloor(&set, 2, 0, 4, 4, 2.0f);  // four voxels up: over the climb
    CompactHeightField field = CBuild(grid, set, false);
    CHECK(field.Neighbor(7, 5, field.First(7, 5), 2) == kNoSpan);
    CHECK(field.Neighbor(8, 5, field.First(8, 5), 0) == kNoSpan);
    CHECK(field.Neighbor(6, 5, field.First(6, 5), 2) == field.First(7, 5));

    TriangleSet low;
    CFloor(&low, 0, 0, 4, 4, 1.0f);
    CFloor(&low, 2, 0, 4, 4, 2.0f, false);  // a downward slab 1 m over the right half
    CompactHeightField under = CBuild(grid, low, false);
    // The floor under the slab has 3 voxels of air (the agent needs 8), so it does not link to the open floor beside
    // it.
    CHECK(under.At(under.First(10, 5)).height == 3);
    CHECK(under.Neighbor(7, 5, under.First(7, 5), 2) == kNoSpan);
}

TEST_CASE("CompactHeightField: the border distances of a room are twice the way to the edge", "[nav][compact]")
{
    const TileGrid grid = CGrid(2.0f, 8);
    TriangleSet set;
    CFloor(&set, 0.25f, 0.25f, 1.75f, 1.75f, 1.0f);  // a room of 6 by 6 columns, 1 to 6
    CompactHeightField field = CBuild(grid, set, false);
    REQUIRE(field.SpanCount() == 36);
    Vector<u8> dist;
    field.BorderDistances(&dist);
    const u8 expect[36] = {0, 0, 0, 0, 0, 0,  //
                           0, 2, 2, 2, 2, 0,  //
                           0, 2, 4, 4, 2, 0,  //
                           0, 2, 4, 4, 2, 0,  //
                           0, 2, 2, 2, 2, 0,  //
                           0, 0, 0, 0, 0, 0};
    REQUIRE(dist.Size() == 36);
    for (u32 i = 0; i < 36; ++i)
    {
        CHECK(dist[i] == expect[i]);
    }
}

TEST_CASE("CompactHeightField: a corridor narrower than twice the radius disappears, a wider one keeps a strip",
          "[nav][compact]")
{
    const TileGrid grid = CGrid(8.0f, 32);
    const u32 radius = RadiusCells(AgentType(), 0.25f);
    CHECK(radius == 2);
    for (const u32 width : {3u, 7u})
    {
        TriangleSet set;
        const f32 z0 = 3.0f;  // column 12
        CFloor(&set, 0, z0, 8, z0 + 0.25f * static_cast<f32>(width), 1.0f);
        CompactHeightField field = CBuild(grid, set, false);
        REQUIRE(field.SpanCount() == 32 * width);
        field.ErodeWalkableArea(radius);
        if (width == 3)
        {
            CHECK(field.WalkableCount() == 0);
        }
        else
        {
            // Rows 14 to 16 of the 12 to 18 band are at least four units from the edge; the two ends of the corridor
            // (the field's edge) cost two columns each.
            CHECK(CArea(field, 16, 12) == kAreaNotWalkable);
            CHECK(CArea(field, 16, 13) == kAreaNotWalkable);
            CHECK(CArea(field, 16, 14) == kAreaGround);
            CHECK(CArea(field, 16, 15) == kAreaGround);
            CHECK(CArea(field, 16, 16) == kAreaGround);
            CHECK(CArea(field, 16, 17) == kAreaNotWalkable);
            CHECK(CArea(field, 1, 15) == kAreaNotWalkable);
            CHECK(CArea(field, 2, 15) == kAreaGround);
        }
    }
}

TEST_CASE("CompactHeightField: a hole leaves a ring of removed spans", "[nav][compact]")
{
    const TileGrid grid = CGrid(6.0f, 24);
    TriangleSet set;
    // A 24 by 24 floor with a 2 by 2 hole at columns 11 and 12: four floor quads around it.
    CFloor(&set, 0, 0, 6, 2.75f, 1.0f);
    CFloor(&set, 0, 3.25f, 6, 6, 1.0f);
    CFloor(&set, 0, 2.75f, 2.75f, 3.25f, 1.0f);
    CFloor(&set, 3.25f, 2.75f, 6, 3.25f, 1.0f);
    CompactHeightField field = CBuild(grid, set, false);
    field.ErodeWalkableArea(2);
    // The hole is columns 11 and 12 both ways: the spans next to it are the edge (distance 0), and a span stays when it
    // is at least 4 units out (2 a column, 3 a diagonal step).
    CHECK(CArea(field, 10, 11) == kAreaNotWalkable);
    CHECK(CArea(field, 9, 11) == kAreaNotWalkable);   // 2
    CHECK(CArea(field, 8, 11) == kAreaGround);        // 4
    CHECK(CArea(field, 11, 9) == kAreaNotWalkable);   // 2
    CHECK(CArea(field, 11, 8) == kAreaGround);        // 4
    CHECK(CArea(field, 10, 10) == kAreaNotWalkable);  // the corner: 2
    CHECK(CArea(field, 10, 9) == kAreaNotWalkable);   // 3, by the diagonal to the edge span at (11, 10)
    CHECK(CArea(field, 9, 9) == kAreaGround);         // 5
}

TEST_CASE("CompactHeightField: volumes set the area of the spans inside, later ones over earlier", "[nav][compact]")
{
    const TileGrid grid = CGrid(4.0f, 16);
    TriangleSet set;
    CFloor(&set, 0, 0, 4, 4, 1.0f);
    CompactHeightField field = CBuild(grid, set, false);
    AreaVolume box;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(0.5f, 0.5f, 0.5f), Vec3(1.5f, 1.5f, 1.5f)), kAreaWater, &box) ==
            Status::Ok);
    AreaVolume cylinder;
    REQUIRE(MakeCylinderVolume(Vec3(3.0f, 0, 3.0f), 0.5f, 0.0f, 2.0f, kAreaRoad, &cylinder) == Status::Ok);
    const Vec3 corners[3] = {Vec3(0.0f, 0, 3.0f), Vec3(1.5f, 0, 3.0f), Vec3(0.0f, 0, 4.0f)};
    AreaVolume triangle;
    REQUIRE(MakePolygonVolume(Span<const Vec3>(corners, 3), 0.0f, 2.0f, kAreaDoor, &triangle) == Status::Ok);
    AreaVolume above;  // over the floor: misses it
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(0, 3, 0), Vec3(4, 4, 4)), kAreaJump, &above) == Status::Ok);
    AreaVolume nogo;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(1.0f, 0.5f, 1.0f), Vec3(1.5f, 1.5f, 1.5f)), kAreaNotWalkable, &nogo) ==
            Status::Ok);
    const AreaVolume volumes[5] = {box, cylinder, triangle, above, nogo};
    field.PaintVolumes(Span<const AreaVolume>(volumes, 5));
    CHECK(CArea(field, 2, 2) == kAreaWater);        // x, z = 0.625, in the box
    CHECK(CArea(field, 4, 4) == kAreaNotWalkable);  // 1.125: the no-go box, last, overwrote the water
    CHECK(CArea(field, 5, 5) == kAreaNotWalkable);  // 1.375: inside the no-go box too
    CHECK(CArea(field, 6, 6) == kAreaGround);       // 1.625: outside both
    CHECK(CArea(field, 12, 12) == kAreaRoad);       // 3.125: in the cylinder
    CHECK(CArea(field, 15, 15) == kAreaGround);     // far corner
    CHECK(CArea(field, 2, 13) == kAreaDoor);        // z = 3.375, x = 0.625, inside the triangle
    CHECK(CArea(field, 8, 14) == kAreaGround);
    // A painted span is never made walkable again once removed: a later volume skips it.
    AreaVolume again;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(1.0f, 0.5f, 1.0f), Vec3(1.5f, 1.5f, 1.5f)), kAreaRoad, &again) ==
            Status::Ok);
    field.PaintVolumes(Span<const AreaVolume>(&again, 1));
    CHECK(CArea(field, 4, 4) == kAreaNotWalkable);
}

TEST_CASE("CompactHeightField: bad volumes are refused", "[nav][compact]")
{
    AreaVolume v;
    const f32 nan = Limits<f32>::QuietNaN();
    CHECK(MakeBoxVolume(Aabb::Empty(), kAreaWater, &v) == Status::InvalidParam);
    CHECK(MakeBoxVolume(Aabb::FromMinMax(Vec3(nan, 0, 0), Vec3(1, 1, 1)), kAreaWater, &v) == Status::InvalidParam);
    CHECK(MakeBoxVolume(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(1, 1, 1)), 64, &v) == Status::InvalidParam);
    CHECK(MakeCylinderVolume(Vec3(0, 0, 0), 0.0f, 0, 1, kAreaWater, &v) == Status::InvalidParam);
    CHECK(MakeCylinderVolume(Vec3(0, 0, 0), 1.0f, 1, 1, kAreaWater, &v) == Status::InvalidParam);
    const Vec3 two[2] = {Vec3(0, 0, 0), Vec3(1, 0, 0)};
    CHECK(MakePolygonVolume(Span<const Vec3>(two, 2), 0, 1, kAreaWater, &v) == Status::InvalidParam);
    const Vec3 bowtie[4] = {Vec3(0, 0, 0), Vec3(2, 0, 2), Vec3(2, 0, 0), Vec3(0, 0, 2)};
    CHECK(MakePolygonVolume(Span<const Vec3>(bowtie, 4), 0, 1, kAreaWater, &v) == Status::InvalidParam);
    const Vec3 line[3] = {Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(2, 0, 0)};
    CHECK(MakePolygonVolume(Span<const Vec3>(line, 3), 0, 1, kAreaWater, &v) == Status::InvalidParam);
    Vector<Vec3> many;
    for (u32 i = 0; i < 17; ++i)
    {
        many.Push(Vec3(static_cast<f32>(i), 0, static_cast<f32>(i * i)));
    }
    CHECK(MakePolygonVolume(Span<const Vec3>(many.Data(), many.Size()), 0, 1, kAreaWater, &v) == Status::InvalidParam);
    // A clockwise triangle is as good as a counter-clockwise one.
    const Vec3 cw[3] = {Vec3(0, 0, 0), Vec3(0, 0, 2), Vec3(2, 0, 0)};
    CHECK(MakePolygonVolume(Span<const Vec3>(cw, 3), 0, 1, kAreaWater, &v) == Status::Ok);
    CompactHeightField none;
    CHECK(CompactHeightField::Build(SolidHeightField(), &none) == Status::InvalidParam);
}

TEST_CASE("CompactHeightField: the median filter removes a single odd cell and keeps a block's middle",
          "[nav][compact]")
{
    const TileGrid grid = CGrid(4.0f, 16);
    TriangleSet set;
    CFloor(&set, 0, 0, 4, 4, 1.0f);
    CompactHeightField field = CBuild(grid, set, false);
    AreaVolume dot;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(2.0f, 0, 2.0f), Vec3(2.2f, 2, 2.2f)), kAreaRoad, &dot) == Status::Ok);
    AreaVolume block;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(0.8f, 0, 0.8f), Vec3(1.6f, 2, 1.6f)), kAreaWater, &block) ==
            Status::Ok);
    const AreaVolume volumes[2] = {dot, block};
    field.PaintVolumes(Span<const AreaVolume>(volumes, 2));
    CHECK(CArea(field, 8, 8) == kAreaRoad);
    CHECK(CArea(field, 4, 4) == kAreaWater);  // 3 by 3 columns, 3 to 5
    CHECK(CArea(field, 3, 3) == kAreaWater);
    field.MedianFilterAreas();
    CHECK(CArea(field, 8, 8) == kAreaGround);  // the lone cell is gone
    CHECK(CArea(field, 4, 4) == kAreaWater);   // the middle of the block stays
    CHECK(CArea(field, 3, 3) == kAreaGround);  // its corner has only four of nine
}

TEST_CASE("CompactHeightField: an empty column has no first span and a field that was never built paints nothing",
          "[nav][compact]")
{
    const TileGrid grid = CGrid(2.0f, 8);
    TriangleSet set;
    CFloor(&set, 0, 0, 0.75f, 2, 1.0f);  // columns 0 to 2
    CFloor(&set, 1.25f, 0, 2, 2, 1.0f);  // columns 5 to 7: 3 and 4 are empty
    CompactHeightField field = CBuild(grid, set, false);
    CHECK(field.Count(3, 3) == 0);
    CHECK(field.First(3, 3) == kNoSpan);
    CHECK(field.First(4, 3) == kNoSpan);
    CHECK(field.First(5, 3) != kNoSpan);
    CHECK(field.First(100, 0) == kNoSpan);
    CompactHeightField empty;
    AreaVolume box;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(1, 1, 1)), kAreaWater, &box) == Status::Ok);
    empty.PaintVolumes(Span<const AreaVolume>(&box, 1));
    empty.ErodeWalkableArea(2);
    empty.MedianFilterAreas();
    CHECK(empty.SpanCount() == 0);
    CHECK(RadiusCells(AgentType(), Limits<f32>::QuietNaN()) == 1);
    AgentType huge;
    huge.radius = 1.0e30f;
    CHECK(RadiusCells(huge, 0.25f) == 0xFFFFFFFFu);
}
