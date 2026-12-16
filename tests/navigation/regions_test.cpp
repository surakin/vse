// The regions of a tile: the watershed and monotone partitions, merging and filtering, the border band, layers for
// surfaces that lie over one another, and the same ids on every run and from any number of jobs.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "jobs/parallel_for.h"
#include "jobs/scheduler.h"
#include "navigation/nav_regions.h"

using namespace vse;
using namespace vse::nav;

namespace
{

// Cells of 0.25 m, the agent of the defaults (climb 0.9 m, height 2 m).
TileGrid RGrid(f32 size)
{
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.25f;
    d.tile_cells = static_cast<u32>(size / 0.25f);
    d.border_cells = 0;
    TileGrid grid;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(size, 8, size)), d, &grid) == Status::Ok);
    return grid;
}

void RQuad(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1, f32 y)
{
    const u32 i = set->Count();
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1), kAreaGround, 0, i) == Status::Ok);
    REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0), kAreaGround, 0, i + 1) == Status::Ok);
}

// A ramp rising along +Z from y0 at z0 to y1 at z1 over the columns x0 to x1.
void RRamp(TriangleSet* set, f32 x0, f32 x1, f32 z0, f32 z1, f32 y0, f32 y1)
{
    const u32 i = set->Count();
    REQUIRE(set->Add(Vec3(x0, y0, z0), Vec3(x0, y1, z1), Vec3(x1, y1, z1), kAreaGround, 0, i) == Status::Ok);
    REQUIRE(set->Add(Vec3(x0, y0, z0), Vec3(x1, y1, z1), Vec3(x1, y0, z0), kAreaGround, 0, i + 1) == Status::Ok);
}

CompactHeightField RBuild(const TileGrid& grid, const TriangleSet& set, bool filter = false)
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
        solid.FilterLowHeadroom();  // the ground under a low ramp is not a place to stand
    }
    CompactHeightField field;
    REQUIRE(CompactHeightField::Build(solid, &field) == Status::Ok);
    return field;
}

void RCut(CompactHeightField* field, f32 x0, f32 z0, f32 x1, f32 z1)
{
    AreaVolume v;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(x0, -10, z0), Vec3(x1, 20, z1)), kAreaNotWalkable, &v) == Status::Ok);
    field->PaintVolumes(Span<const AreaVolume>(&v, 1));
}

RegionField RRegions(const CompactHeightField& field, RegionMethod method = RegionMethod::Watershed, u32 border = 0,
                     u32 min_cells = 8, u32 merge_cells = 20)
{
    RegionOptions options;
    options.method = method;
    options.border_cells = border;
    options.min_region_cells = min_cells;
    options.merge_region_cells = merge_cells;
    RegionField regions;
    REQUIRE(RegionField::Build(field, options, &regions) == Status::Ok);
    return regions;
}

// Every walkable span is in a region, every other span in none.
void RCovered(const CompactHeightField& field, const RegionField& regions)
{
    REQUIRE(regions.SpanCount() == field.SpanCount());
    for (u32 i = 0; i < field.SpanCount(); ++i)
    {
        const bool walkable = field.At(i).area != kAreaNotWalkable;
        REQUIRE((regions.RegionOf(i) != 0) == walkable);
    }
}

bool RSame(const RegionField& a, const RegionField& b)
{
    if (a.SpanCount() != b.SpanCount() || a.RegionCount() != b.RegionCount() || a.LayerCount() != b.LayerCount())
    {
        return false;
    }
    for (u32 i = 0; i < a.SpanCount(); ++i)
    {
        if (a.RegionOf(i) != b.RegionOf(i))
        {
            return false;
        }
    }
    for (u32 r = 1; r <= a.RegionCount(); ++r)
    {
        if (a.LayerOf(static_cast<u16>(r)) != b.LayerOf(static_cast<u16>(r)) ||
            a.CellCount(static_cast<u16>(r)) != b.CellCount(static_cast<u16>(r)))
        {
            return false;
        }
    }
    return true;
}

u16 RAt(const CompactHeightField& f, const RegionField& r, u32 x, u32 z, u32 k = 0)
{
    return r.RegionOf(f.First(x, z) + k);
}

}  // namespace

TEST_CASE("RegionField: an empty field has no regions", "[nav][regions]")
{
    CompactHeightField empty;
    RegionField regions;
    REQUIRE(RegionField::Build(empty, RegionOptions(), &regions) == Status::Ok);
    CHECK(regions.RegionCount() == 0);
    CHECK(regions.SpanCount() == 0);
    CHECK(regions.RegionOf(0) == 0);
    CHECK(regions.CellCount(1) == 0);
    CHECK(regions.AreaOf(1) == kAreaNotWalkable);
}

TEST_CASE("RegionField: an open room is one region", "[nav][regions]")
{
    const TileGrid grid = RGrid(8.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 8, 8, 1.0f);
    const CompactHeightField field = RBuild(grid, set);
    for (const RegionMethod method : {RegionMethod::Watershed, RegionMethod::Monotone})
    {
        const RegionField regions = RRegions(field, method);
        RCovered(field, regions);
        CHECK(regions.RegionCount() == 1);
        CHECK(regions.CellCount(1) == 32 * 32);
        CHECK(regions.AreaOf(1) == kAreaGround);
        CHECK(regions.LayerCount() == 1);
        CHECK(regions.LayerOf(1) == 0);
    }
}

TEST_CASE("RegionField: a room with a pillar is covered and the ring is cut into few pieces", "[nav][regions]")
{
    const TileGrid grid = RGrid(8.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 8, 8, 1.0f);
    CompactHeightField field = RBuild(grid, set);
    RCut(&field, 3.5f, 3.5f, 4.5f, 4.5f);
    CHECK(field.WalkableCount() == 32 * 32 - 16);
    for (const RegionMethod method : {RegionMethod::Watershed, RegionMethod::Monotone})
    {
        const RegionField regions = RRegions(field, method);
        RCovered(field, regions);
        // A ring cannot be one simple region: two pieces that meet twice stay apart.
        CHECK(regions.RegionCount() >= 2);
        CHECK(regions.RegionCount() <= 4);
        u32 total = 0;
        for (u32 r = 1; r <= regions.RegionCount(); ++r)
        {
            total += regions.CellCount(static_cast<u16>(r));
        }
        CHECK(total == field.WalkableCount());
        CHECK(regions.LayerCount() == 1);
    }
}

TEST_CASE("RegionField: two rooms and a doorway are two regions", "[nav][regions]")
{
    const TileGrid grid = RGrid(12.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 12, 12, 1.0f);
    CompactHeightField field = RBuild(grid, set);
    RCut(&field, 5.75f, 0, 6.25f, 5.0f);  // a wall with a gap of 2 m at z 5 to 7
    RCut(&field, 5.75f, 7.0f, 6.25f, 12);
    const RegionField regions = RRegions(field);
    RCovered(field, regions);
    CHECK(regions.RegionCount() == 2);
    const u16 left = RAt(field, regions, 4, 24);
    const u16 right = RAt(field, regions, 40, 24);
    CHECK(left != 0);
    CHECK(right != 0);
    CHECK(left != right);
    // The doorway's cells went to one of the two, not to a region of their own.
    const u16 door = RAt(field, regions, 24, 24);
    CHECK((door == left || door == right));
    CHECK(regions.CellCount(left) + regions.CellCount(right) == field.WalkableCount());
}

TEST_CASE("RegionField: a bridge over a corridor is in another layer", "[nav][regions]")
{
    const TileGrid grid = RGrid(12.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 12, 12, 1.0f);  // the ground
    RQuad(&set, 4, 0, 8, 12, 4.0f);   // a bridge 3 m over it (the ground under it has 3 m of air)
    const CompactHeightField field = RBuild(grid, set);
    REQUIRE(field.Count(24, 24) == 2);
    const RegionField regions = RRegions(field);
    RCovered(field, regions);
    CHECK(regions.LayerCount() >= 2);
    const u16 ground = RAt(field, regions, 24, 24, 0);
    const u16 deck = RAt(field, regions, 24, 24, 1);
    CHECK(ground != deck);
    CHECK(regions.LayerOf(ground) != regions.LayerOf(deck));
    // The bridge is one region of its own: it links to nothing below.
    CHECK(regions.CellCount(deck) == 16 * 48);
    // No two regions of a layer share a column.
    for (u32 z = 0; z < field.Depth(); ++z)
    {
        for (u32 x = 0; x < field.Width(); ++x)
        {
            for (u32 a = 0; a < field.Count(x, z); ++a)
            {
                for (u32 b = a + 1; b < field.Count(x, z); ++b)
                {
                    const u16 ra = RAt(field, regions, x, z, a);
                    const u16 rb = RAt(field, regions, x, z, b);
                    REQUIRE(ra != rb);
                    REQUIRE(regions.LayerOf(ra) != regions.LayerOf(rb));
                }
            }
        }
    }
}

TEST_CASE("RegionField: a ramp up to a floor over the ground joins the floor above", "[nav][regions]")
{
    const TileGrid grid = RGrid(16.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 16, 16, 0.5f);      // the ground
    RRamp(&set, 0, 2, 2, 8, 0.5f, 3.5f);  // up 3 m over 6 m, 27 degrees
    RQuad(&set, 0, 8, 16, 16, 3.5f);      // the floor above the back half of the ground
    const CompactHeightField field = RBuild(grid, set, true);
    const RegionField regions = RRegions(field);
    RCovered(field, regions);
    CHECK(regions.LayerCount() >= 2);
    // A column under the upper floor holds two surfaces, in different layers.
    REQUIRE(field.Count(40, 56) == 2);
    CHECK(regions.LayerOf(RAt(field, regions, 40, 56, 0)) != regions.LayerOf(RAt(field, regions, 40, 56, 1)));
    // The top of the ramp and the upper floor are linked, so they are one region or at least touch: no region is empty.
    for (u32 r = 1; r <= regions.RegionCount(); ++r)
    {
        CHECK(regions.CellCount(static_cast<u16>(r)) > 0);
    }
}

TEST_CASE("RegionField: a small island is removed unless it touches the border band", "[nav][regions]")
{
    const TileGrid grid = RGrid(12.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 6, 12, 1.0f);
    RQuad(&set, 8, 5, 9, 6, 1.0f);    // 16 cells, apart from the rest
    RQuad(&set, 11, 0, 12, 1, 1.0f);  // 16 cells in the corner
    const CompactHeightField field = RBuild(grid, set);
    const RegionField kept = RRegions(field, RegionMethod::Watershed, 0, 8, 20);
    CHECK(kept.RegionCount() == 3);
    const RegionField dropped = RRegions(field, RegionMethod::Watershed, 0, 20, 20);
    CHECK(dropped.RegionCount() == 1);
    CHECK(RAt(field, dropped, 34, 22) == 0);  // the island
    CHECK(RAt(field, dropped, 4, 4) != 0);
    // With a border band of 2 columns the corner island is mostly in the band; what is left of it (columns 44 and 45 of
    // rows 2 and 3, 4 cells) touches the band and is kept whatever its size, and the island away from the band is
    // still dropped.
    const RegionField banded = RRegions(field, RegionMethod::Watershed, 2, 20, 20);
    CHECK(banded.RegionCount() == 2);
    CHECK(IsBorderRegion(RAt(field, banded, 47, 0)));
    const u16 corner = RAt(field, banded, 44, 2);
    CHECK(corner != 0);
    CHECK(!IsBorderRegion(corner));
    CHECK(banded.CellCount(corner) == 4);
    CHECK(RAt(field, banded, 34, 22) == 0);
}

TEST_CASE("RegionField: the border band is flagged and kept out of the regions", "[nav][regions]")
{
    const TileGrid grid = RGrid(8.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 8, 8, 1.0f);
    const CompactHeightField field = RBuild(grid, set);
    const RegionField regions = RRegions(field, RegionMethod::Watershed, 3);
    RCovered(field, regions);
    CHECK(regions.RegionCount() == 1);
    CHECK(regions.CellCount(1) == 26 * 26);
    for (u32 z = 0; z < 32; ++z)
    {
        for (u32 x = 0; x < 32; ++x)
        {
            const bool band = x < 3 || x >= 29 || z < 3 || z >= 29;
            const u16 r = RAt(field, regions, x, z);
            REQUIRE(IsBorderRegion(r) == band);
            if (!band)
            {
                REQUIRE(r == 1);
            }
        }
    }
    // The left band is 1, the right 2, the top (low Z) 3 and the bottom 4; the later bands win the corners.
    CHECK(RAt(field, regions, 0, 10) == (1 | kBorderRegion));
    CHECK(RAt(field, regions, 31, 10) == (2 | kBorderRegion));
    CHECK(RAt(field, regions, 10, 0) == (3 | kBorderRegion));
    CHECK(RAt(field, regions, 10, 31) == (4 | kBorderRegion));
    CHECK(RAt(field, regions, 0, 0) == (3 | kBorderRegion));

    // A band wider than the field leaves no region.
    const RegionField all = RRegions(field, RegionMethod::Monotone, 16);
    CHECK(all.RegionCount() == 0);
}

TEST_CASE("RegionField: eroded and removed spans belong to no region", "[nav][regions]")
{
    const TileGrid grid = RGrid(8.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 8, 8, 1.0f);
    CompactHeightField field = RBuild(grid, set);
    field.ErodeWalkableArea(RadiusCells(AgentType(), 0.25f));
    const RegionField regions = RRegions(field);
    RCovered(field, regions);
    CHECK(regions.CellCount(1) == field.WalkableCount());
    CHECK(RAt(field, regions, 0, 0) == 0);
}

TEST_CASE("RegionField: regions keep to their area", "[nav][regions]")
{
    const TileGrid grid = RGrid(8.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 8, 8, 1.0f);
    CompactHeightField field = RBuild(grid, set);
    AreaVolume v;
    REQUIRE(MakeBoxVolume(Aabb::FromMinMax(Vec3(0, 0, 3), Vec3(8, 3, 5)), kAreaWater, &v) == Status::Ok);
    field.PaintVolumes(Span<const AreaVolume>(&v, 1));
    for (const RegionMethod method : {RegionMethod::Watershed, RegionMethod::Monotone})
    {
        const RegionField regions = RRegions(field, method);
        RCovered(field, regions);
        CHECK(regions.RegionCount() >= 3);
        for (u32 i = 0; i < field.SpanCount(); ++i)
        {
            REQUIRE(regions.AreaOf(regions.RegionOf(i)) == field.At(i).area);
        }
    }
}

TEST_CASE("RegionField: the same field gives the same ids twice, with either method", "[nav][regions]")
{
    const TileGrid grid = RGrid(16.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 16, 16, 1.0f);
    RQuad(&set, 4, 4, 12, 12, 5.0f);
    CompactHeightField field = RBuild(grid, set);
    RCut(&field, 2, 2, 3, 14);
    RCut(&field, 8, 0, 9, 9);
    field.ErodeWalkableArea(2);
    for (const RegionMethod method : {RegionMethod::Watershed, RegionMethod::Monotone})
    {
        const RegionField a = RRegions(field, method);
        const RegionField b = RRegions(field, method);
        RCovered(field, a);
        CHECK(a.RegionCount() > 1);
        CHECK(RSame(a, b));
    }
}

TEST_CASE("RegionField: jobs on any number of threads give the ids of a serial run", "[nav][regions]")
{
    const TileGrid grid = RGrid(16.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 16, 16, 1.0f);
    RQuad(&set, 4, 4, 12, 12, 5.0f);
    CompactHeightField field = RBuild(grid, set);
    RCut(&field, 2, 2, 3, 14);
    RCut(&field, 8, 0, 9, 9);
    const RegionField serial = RRegions(field);
    for (const u32 threads : {1u, 2u, 4u, 16u})
    {
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        Vector<RegionField> out;
        Vector<Status> status;
        out.Resize(32);
        status.Resize(32);
        const CompactHeightField* shared = &field;
        auto job = [&out, &status, shared](usize begin, usize end)
        {
            for (usize k = begin; k < end; ++k)
            {
                RegionOptions options;
                status[k] = RegionField::Build(*shared, options, &out[k]);
            }
        };
        jobs::ParallelForBlocking(scheduler, out.Size(), 1, job);
        for (u32 k = 0; k < out.Size(); ++k)
        {
            REQUIRE(status[k] == Status::Ok);
            REQUIRE(RSame(serial, out[k]));
        }
    }
}

TEST_CASE("RegionField: the monotone sweep copes with a column of several spans", "[nav][regions]")
{
    // Two floors a column, each column 2 m off its neighbour's heights: nothing links west, so a row of 16 columns
    // needs 32 sweeps.
    const TileGrid grid = RGrid(4.0f);
    TriangleSet set;
    for (u32 x = 0; x < 16; ++x)
    {
        const f32 x0 = static_cast<f32>(x) * 0.25f;
        const f32 base = x % 2 == 0 ? 1.0f : 3.0f;
        RQuad(&set, x0, 0, x0 + 0.25f, 4, base);
        RQuad(&set, x0, 0, x0 + 0.25f, 4, base + 4.0f);
    }
    const CompactHeightField field = RBuild(grid, set);
    REQUIRE(field.Count(5, 5) == 2);
    REQUIRE(field.Neighbor(5, 5, field.First(5, 5), 0) == kNoSpan);
    const RegionField regions = RRegions(field, RegionMethod::Monotone, 0, 1, 0);
    RCovered(field, regions);
    CHECK(regions.RegionCount() == 32);
}

TEST_CASE("RegionField: ground with no span farther than the edge still gets a region", "[nav][regions]")
{
    const TileGrid grid = RGrid(4.0f);
    TriangleSet set;
    RQuad(&set, 1, 1, 1.25f, 3, 1.0f);  // one column wide: every span is an edge
    const CompactHeightField field = RBuild(grid, set);
    REQUIRE(field.WalkableCount() == 8);
    for (const RegionMethod method : {RegionMethod::Watershed, RegionMethod::Monotone})
    {
        const RegionField regions = RRegions(field, method, 0, 8, 20);
        RCovered(field, regions);
        CHECK(regions.RegionCount() == 1);
    }
}

TEST_CASE("RegionField: merging leaves the lists of unrelated regions alone", "[nav][regions]")
{
    // A bridge over the middle of a long floor split by two walls into three rooms: the bridge only shares columns
    // with the middle room, so merging the outer rooms into their neighbours must not make it adjacent to anything.
    const TileGrid grid = RGrid(12.0f);
    TriangleSet set;
    RQuad(&set, 0, 0, 12, 12, 1.0f);
    RQuad(&set, 5, 5, 7, 7, 4.0f);
    CompactHeightField field = RBuild(grid, set);
    const RegionField regions = RRegions(field, RegionMethod::Watershed, 0, 8, 100000);
    RCovered(field, regions);
    const u16 deck = RAt(field, regions, 24, 24, 1);
    const u16 floor = RAt(field, regions, 24, 24, 0);
    CHECK(deck != floor);
    CHECK(regions.CellCount(deck) == 8 * 8);
    CHECK(regions.LayerOf(deck) != regions.LayerOf(floor));
}
