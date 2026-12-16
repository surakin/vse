// The solid height field (Phase 30 Day 544): voxelization by integer clipping, the walkable marks and filters, the span
// budget, hostile input, and the same surface from any tile width.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/limits.h"
#include "navigation/nav_voxel.h"
#include "string_view.h"

using namespace vse;
using namespace vse::nav;

namespace
{

// Cells of 0.25 m, so a metre is 4 columns and 4 voxels: the climb of 0.9 m is 3 voxels and the 2 m agent is 8.
TileGridDesc Desc(u32 tile_cells, u32 border)
{
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.25f;
    d.tile_cells = tile_cells;
    d.border_cells = border;
    return d;
}

TileGrid Grid(f32 size, f32 height, u32 tile_cells, u32 border)
{
    TileGrid grid;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(size, height, size)), Desc(tile_cells, border),
                             &grid) == Status::Ok);
    return grid;
}

AgentType Agent()
{
    return AgentType();  // 0.5 m radius, 2 m tall, 0.9 m climb, 45 degrees
}

// A quad in the XZ plane at a height, facing up (or down when `up` is false).
void Quad(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1, f32 y, AreaId area = kAreaGround, bool up = true)
{
    const u32 i = set->Count();
    if (up)
    {
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1), area, 0, i) == Status::Ok);
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0), area, 0, i + 1) == Status::Ok);
    }
    else
    {
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x0, y, z1), area, 0, i) == Status::Ok);
        REQUIRE(set->Add(Vec3(x0, y, z0), Vec3(x1, y, z0), Vec3(x1, y, z1), area, 0, i + 1) == Status::Ok);
    }
}

// A vertical wall across Z at x, between two heights.
void Riser(TriangleSet* set, f32 x, f32 z0, f32 z1, f32 y0, f32 y1)
{
    const u32 i = set->Count();
    REQUIRE(set->Add(Vec3(x, y0, z0), Vec3(x, y1, z0), Vec3(x, y1, z1), kAreaGround, 0, i) == Status::Ok);
    REQUIRE(set->Add(Vec3(x, y0, z0), Vec3(x, y1, z1), Vec3(x, y0, z1), kAreaGround, 0, i + 1) == Status::Ok);
}

SolidHeightField Voxelize(const TileGrid& grid, TileCoord tile, const TriangleSet& set,
                          u32 max_spans = kDefaultMaxSpans)
{
    SolidHeightField field;
    REQUIRE(SolidHeightField::Create(grid, tile, Agent(), max_spans, &field) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    REQUIRE(field.Rasterize(set, bins.Triangles(grid.IndexOf(tile))) == Status::Ok);
    return field;
}

void ApplyFilters(SolidHeightField* field)
{
    field->FilterLowHangingObstacles();
    field->FilterLedges();
    field->FilterLowHeadroom();
}

// The spans of one column as text: `[min,max)area` for each, separated by spaces.
bool ColumnIs(const SolidHeightField& field, u32 x, u32 z, const char* text)
{
    Vector<char> out;
    for (u32 s = field.First(x, z); s != kNoSpan; s = field.At(s).next)
    {
        const SolidSpan& span = field.At(s);
        if (out.Size() > 0)
        {
            out.Push(' ');
        }
        const auto number = [&out](u32 v)
        {
            char digits[12];
            u32 n = 0;
            do
            {
                digits[n++] = static_cast<char>('0' + v % 10);
                v /= 10;
            } while (v != 0);
            while (n > 0)
            {
                out.Push(digits[--n]);
            }
        };
        out.Push('[');
        number(span.min);
        out.Push(',');
        number(span.max);
        out.Push(')');
        number(span.area);
    }
    const StringView got(out.Data(), out.Size());
    return got == StringView(text);
}

}  // namespace

TEST_CASE("SolidHeightField: a flat floor is one walkable span a column, and its edge is a ledge", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 4.0f, 8, 0);  // 8 by 8 columns, 17 voxels tall
    TriangleSet set;
    Quad(&set, 0, 0, 2, 2, 1.0f);
    SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
    CHECK(field.Width() == 8);
    CHECK(field.Height() == 17);
    CHECK(field.ClimbVoxels() == 3);
    CHECK(field.HeightVoxels() == 8);
    CHECK(field.SpanCount() == 64);
    CHECK(field.WalkableCount() == 64);
    CHECK(ColumnIs(field, 0, 0, "[4,5)1"));
    CHECK(ColumnIs(field, 7, 7, "[4,5)1"));
    ApplyFilters(&field);
    CHECK(field.SpanCount() == 64);
    CHECK(field.WalkableCount() == 36);  // the ring of edge columns drops: the field's edge is a ledge
    CHECK(ColumnIs(field, 0, 3, "[4,5)0"));
    CHECK(ColumnIs(field, 3, 3, "[4,5)1"));
}

TEST_CASE("SolidHeightField: a triangle that ends on a cell line does not reach the next column", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 4.0f, 8, 0);
    TriangleSet set;
    Quad(&set, 0.5f, 0.5f, 1.0f, 1.0f, 1.0f);  // exactly columns 2 and 3
    const SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
    CHECK(field.SpanCount() == 4);
    CHECK(ColumnIs(field, 2, 2, "[4,5)1"));
    CHECK(ColumnIs(field, 3, 3, "[4,5)1"));
    CHECK(ColumnIs(field, 4, 3, ""));
    CHECK(ColumnIs(field, 3, 4, ""));
    CHECK(ColumnIs(field, 1, 2, ""));
}

TEST_CASE("SolidHeightField: a ramp below the slope limit is walkable and one above it is not", "[nav][voxel]")
{
    const TileGrid grid = Grid(4.0f, 8.0f, 16, 0);
    for (const f32 rise : {0.9f, 1.1f})
    {
        TriangleSet set;
        // Rising along X by `rise` metres a metre, across all of Z.
        REQUIRE(set.Add(Vec3(0, 0, 0), Vec3(0, 0, 4), Vec3(4, 4 * rise, 4), kAreaGround, 0, 0) == Status::Ok);
        REQUIRE(set.Add(Vec3(0, 0, 0), Vec3(4, 4 * rise, 4), Vec3(4, 4 * rise, 0), kAreaGround, 0, 1) == Status::Ok);
        const SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
        CHECK(field.SpanCount() > 0);
        CHECK((field.WalkableCount() == field.SpanCount()) == (rise < 1.0f));
        CHECK((field.WalkableCount() == 0) == (rise > 1.0f));
    }
}

TEST_CASE("SolidHeightField: steps up to the climb height are walkable, a taller one leaves a ledge", "[nav][voxel]")
{
    const TileGrid grid = Grid(4.0f, 8.0f, 16, 0);
    for (const f32 step : {0.75f, 1.0f})  // 3 voxels (the climb) and 4 voxels (over it)
    {
        TriangleSet set;
        Quad(&set, 0, 0, 2, 4, 1.0f);                // the lower tread: columns 0 to 7
        Quad(&set, 2, 0, 4, 4, 1.0f + step);         // the upper tread: columns 8 to 15
        Riser(&set, 2.0f, 0, 4, 1.0f, 1.0f + step);  // on the line, so in column 8
        SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
        CHECK(ColumnIs(field, 7, 5, "[4,5)1"));
        if (step < 0.8f)
        {
            CHECK(ColumnIs(field, 8, 5, "[4,8)1"));  // the riser merged into the upper tread
        }
        else
        {
            CHECK(ColumnIs(field, 8, 5, "[4,9)1"));
        }
        ApplyFilters(&field);
        const bool lower_walks = field.At(field.First(7, 5)).area != kAreaNotWalkable;
        const bool upper_walks = field.At(field.First(8, 5)).area != kAreaNotWalkable;
        CHECK(lower_walks);
        CHECK(upper_walks == (step < 0.8f));  // its lower neighbour is a drop of 4 voxels, one more than the climb
    }
}

TEST_CASE("SolidHeightField: a low ceiling takes the floor's walkable mark", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 8.0f, 8, 0);
    for (const f32 ceiling : {1.5f, 3.0f})  // 1 m and 2.5 m over a floor at 0.5 m; the agent needs 2 m
    {
        TriangleSet set;
        Quad(&set, 0, 0, 2, 2, 0.5f);
        Quad(&set, 0, 0, 2, 2, ceiling, kAreaGround, false);
        SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
        CHECK(field.WalkableCount() == 64);  // the ceiling faces down: not walkable but solid
        CHECK(ColumnIs(field, 3, 3, ceiling < 2.0f ? "[2,3)1 [6,7)0" : "[2,3)1 [12,13)0"));
        field.FilterLowHeadroom();
        CHECK(field.WalkableCount() == (ceiling < 2.0f ? 0u : 64u));
    }
}

TEST_CASE("SolidHeightField: a ledge over a drop is unwalkable and the floor below stays", "[nav][voxel]")
{
    const TileGrid grid = Grid(4.0f, 8.0f, 16, 0);
    TriangleSet set;
    Quad(&set, 0, 0, 2, 4, 2.0f);  // the high floor: columns 0 to 7, voxel 8
    Quad(&set, 2, 0, 4, 4, 1.0f);  // the low floor: a drop of 1 m, 4 voxels
    SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
    ApplyFilters(&field);
    CHECK(field.At(field.First(6, 8)).area == kAreaGround);       // one column in from the edge
    CHECK(field.At(field.First(7, 8)).area == kAreaNotWalkable);  // the lip
    CHECK(field.At(field.First(8, 8)).area == kAreaGround);       // below, next to the wall of the drop
    CHECK(field.At(field.First(12, 8)).area == kAreaGround);
}

TEST_CASE("SolidHeightField: an obstacle the agent steps onto is walkable", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 8.0f, 8, 0);
    TriangleSet set;
    Quad(&set, 0, 0, 2, 2, 1.0f);
    Quad(&set, 0, 0, 2, 2, 1.75f, kAreaGround, false);  // a steep or downward slab 0.75 m up with a gap under it
    SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
    CHECK(ColumnIs(field, 3, 3, "[4,5)1 [7,8)0"));
    field.FilterLowHangingObstacles();
    CHECK(ColumnIs(field, 3, 3, "[4,5)1 [7,8)1"));  // 3 voxels above the floor's top: within the climb
}

TEST_CASE("SolidHeightField: overlapping areas merge to the larger, whichever came first", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 4.0f, 8, 0);
    for (const bool road_first : {true, false})
    {
        TriangleSet set;
        if (road_first)
        {
            Quad(&set, 0, 0, 1, 1, 1.0f, kAreaRoad);
            Quad(&set, 0, 0, 2, 2, 1.0f, kAreaGround);
        }
        else
        {
            Quad(&set, 0, 0, 2, 2, 1.0f, kAreaGround);
            Quad(&set, 0, 0, 1, 1, 1.0f, kAreaRoad);
        }
        const SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
        CHECK(ColumnIs(field, 1, 1, "[4,5)3"));
        CHECK(ColumnIs(field, 6, 6, "[4,5)1"));
    }
}

TEST_CASE("SolidHeightField: the span budget, bad input and a world too tall are refused", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 4.0f, 8, 0);
    TriangleSet set;
    Quad(&set, 0, 0, 2, 2, 1.0f);
    SolidHeightField field;
    REQUIRE(SolidHeightField::Create(grid, TileCoord{0, 0}, Agent(), 10, &field) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    CHECK(field.Rasterize(set, bins.Triangles(0)) == Status::Budget);
    CHECK(field.SpanCount() <= 10);
    // An index outside the set changes nothing.
    SolidHeightField other;
    REQUIRE(SolidHeightField::Create(grid, TileCoord{0, 0}, Agent(), 100, &other) == Status::Ok);
    const u32 bad[2] = {0, 99};
    CHECK(other.Rasterize(set, Span<const u32>(bad, 2)) == Status::InvalidParam);
    CHECK(other.SpanCount() == 0);
    // A tile outside the grid, an empty grid and a bad agent.
    CHECK(SolidHeightField::Create(grid, TileCoord{3, 0}, Agent(), 100, &other) == Status::InvalidParam);
    CHECK(SolidHeightField::Create(TileGrid(), TileCoord{0, 0}, Agent(), 100, &other) == Status::InvalidParam);
    AgentType bad_agent;
    bad_agent.radius = Limits<f32>::QuietNaN();
    CHECK(SolidHeightField::Create(grid, TileCoord{0, 0}, bad_agent, 100, &other) == Status::InvalidParam);
    // 65,536 voxels of height is one too many.
    TileGrid tall;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(2, 16384.0f, 2)), Desc(8, 0), &tall) == Status::Ok);
    CHECK(SolidHeightField::Create(tall, TileCoord{0, 0}, Agent(), 100, &other) == Status::Budget);
    // A corner a million metres away is beyond the lattice at a fine cell size.
    TileGridDesc fine = Desc(8, 0);
    fine.cell_size = 0.01f;
    TileGrid fine_grid;
    REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(1, 1, 1)), fine, &fine_grid) == Status::Ok);
    TriangleSet far;
    REQUIRE(far.Add(Vec3(0, 0, 0), Vec3(0, 0, 900000), Vec3(1, 0, 0), kAreaGround, 0, 0) == Status::Ok);
    SolidHeightField fine_field;
    REQUIRE(SolidHeightField::Create(fine_grid, TileCoord{0, 0}, Agent(), 100, &fine_field) == Status::Ok);
    const u32 all[1] = {0};
    CHECK(fine_field.Rasterize(far, Span<const u32>(all, 1)) == Status::InvalidParam);
}

TEST_CASE("SolidHeightField: the dump is one line a column that has spans", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 4.0f, 8, 0);
    TriangleSet set;
    Quad(&set, 0.5f, 0.5f, 0.75f, 0.75f, 1.0f);
    const SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
    Vector<char> text;
    field.Dump(&text);
    CHECK(StringView(text.Data(), text.Size()) == StringView("2 2: [4,5)1\n"));
}

TEST_CASE("SolidHeightField: any tile width gives the same surface where the tiles are inside", "[nav][voxel]")
{
    TriangleSet set;
    Quad(&set, 0, 0, 12, 12, 0.5f);
    // A ramp rising along X from the floor, across Z 2 to 5, and a stair at the far side.
    REQUIRE(set.Add(Vec3(3, 0.5f, 2), Vec3(3, 0.5f, 5), Vec3(6, 2.0f, 5), kAreaGround, 0, set.Count()) == Status::Ok);
    REQUIRE(set.Add(Vec3(3, 0.5f, 2), Vec3(6, 2.0f, 5), Vec3(6, 2.0f, 2), kAreaGround, 0, set.Count()) == Status::Ok);
    for (u32 s = 0; s < 4; ++s)
    {
        const f32 x = 7.0f + static_cast<f32>(s);
        const f32 y = 0.5f + 0.5f * static_cast<f32>(s + 1);
        Quad(&set, x, 7, x + 1, 11, y, kAreaRoad);
        Riser(&set, x, 7, 11, y - 0.5f, y);
    }
    // The same level in tiles of 24 and of 16 columns, each with a border of 4: compare every column of the world.
    const u32 widths[2] = {24, 16};
    Vector<Vector<char>> columns[2];
    for (u32 w = 0; w < 2; ++w)
    {
        const TileGrid grid = Grid(12.0f, 4.0f, widths[w], 4);
        columns[w].Resize(48 * 48);
        for (u32 t = 0; t < grid.TileCount(); ++t)
        {
            const TileCoord tile = grid.CoordOf(t);
            SolidHeightField field = Voxelize(grid, tile, set);
            ApplyFilters(&field);
            for (u32 z = 0; z < widths[w]; ++z)
            {
                for (u32 x = 0; x < widths[w]; ++x)
                {
                    const u32 ax = tile.x * widths[w] + x;
                    const u32 az = tile.z * widths[w] + z;
                    if (ax >= 48 || az >= 48)
                    {
                        continue;
                    }
                    Vector<char>& text = columns[w][az * 48 + ax];
                    for (u32 s = field.First(x + 4, z + 4); s != kNoSpan; s = field.At(s).next)
                    {
                        const SolidSpan& span = field.At(s);
                        text.Push(static_cast<char>('A' + span.min % 26));
                        text.Push(static_cast<char>('A' + span.max % 26));
                        text.Push(static_cast<char>('0' + span.area));
                        text.Push(static_cast<char>('a' + span.min / 26));
                        text.Push(static_cast<char>('a' + span.max / 26));
                    }
                }
            }
        }
    }
    u32 nonempty = 0;
    for (u32 c = 0; c < 48 * 48; ++c)
    {
        REQUIRE(columns[0][c].Size() == columns[1][c].Size());
        for (usize k = 0; k < columns[0][c].Size(); ++k)
        {
            REQUIRE(columns[0][c][k] == columns[1][c][k]);
        }
        nonempty += columns[0][c].Size() > 0 ? 1u : 0u;
    }
    CHECK(nonempty == 48 * 48);
}

TEST_CASE("SolidHeightField: a floor under a tall wall keeps the wall's area, in either order", "[nav][voxel]")
{
    const TileGrid grid = Grid(2.0f, 8.0f, 8, 0);
    for (const bool wall_first : {true, false})
    {
        TriangleSet set;
        if (wall_first)
        {
            Riser(&set, 1.0f, 0, 2, 1.0f, 4.0f);
            Quad(&set, 0, 0, 2, 2, 1.0f);
        }
        else
        {
            Quad(&set, 0, 0, 2, 2, 1.0f);
            Riser(&set, 1.0f, 0, 2, 1.0f, 4.0f);
        }
        const SolidHeightField field = Voxelize(grid, TileCoord{0, 0}, set);
        CHECK(ColumnIs(field, 4, 3, "[4,16)0"));  // the wall's column: its top is 12 voxels over the floor's
        CHECK(ColumnIs(field, 2, 3, "[4,5)1"));
    }
}
