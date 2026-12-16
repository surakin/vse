// The tile grid and the sorting of triangles into tiles (Phase 30 Day 543): sizes, bounds, the tiles a change touches,
// and bins that are the same for any number of threads.
#include <catch2/catch_test_macros.hpp>

#include "algorithm.h"
#include "jobs/scheduler.h"
#include "lang/limits.h"
#include "lang/scalar.h"
#include "navigation/tile_grid.h"
#include "renderer/mesh.h"

using namespace vse;
using namespace vse::nav;

namespace
{

TileGridDesc Desc()
{
    TileGridDesc d;
    d.cell_size = 0.5f;
    d.tile_cells = 20;   // 10 m
    d.border_cells = 4;  // 2 m
    return d;
}

Aabb World(f32 x, f32 z)
{
    return Aabb::FromMinMax(Vec3(0, -1, 0), Vec3(x, 5, z));
}

TileGrid Grid(f32 x, f32 z)
{
    TileGrid grid;
    REQUIRE(TileGrid::Create(World(x, z), Desc(), &grid) == Status::Ok);
    return grid;
}

bool Overlap(const Aabb& a, const Aabb& b)
{
    return a.max.x >= b.min.x && a.min.x <= b.max.x && a.max.z >= b.min.z && a.min.z <= b.max.z;
}

Aabb BoxOf(const SourceTriangle& t)
{
    return Aabb::FromMinMax(Vec3(Min(t.a.x, Min(t.b.x, t.c.x)), 0, Min(t.a.z, Min(t.b.z, t.c.z))),
                            Vec3(Max(t.a.x, Max(t.b.x, t.c.x)), 0, Max(t.a.z, Max(t.b.z, t.c.z))));
}

}  // namespace

TEST_CASE("TileGrid: the world is cut into tiles from its minimum corner", "[nav][tiles]")
{
    const TileGrid grid = Grid(35.0f, 12.0f);
    CHECK(grid.TilesX() == 4);  // 10 m tiles over 35 m
    CHECK(grid.TilesZ() == 2);
    CHECK(grid.TileCount() == 8);
    CHECK(grid.TileWidth() == 10.0f);
    CHECK(grid.BorderWidth() == 2.0f);
    const Aabb t = grid.TileBounds(TileCoord{1, 1});
    CHECK(t.min.x == 10.0f);
    CHECK(t.max.x == 20.0f);
    CHECK(t.min.z == 10.0f);
    CHECK(t.min.y == -1.0f);
    CHECK(t.max.y == 5.0f);
    const Aabb b = grid.BuildBounds(TileCoord{1, 1});
    CHECK(b.min.x == 8.0f);
    CHECK(b.max.z == 22.0f);
    CHECK(grid.TileBounds(TileCoord{4, 0}).IsEmpty());
    CHECK(grid.BuildBounds(TileCoord{-1, 0}).IsEmpty());
    // Index and coordinate go both ways.
    for (u32 i = 0; i < grid.TileCount(); ++i)
    {
        CHECK(grid.IndexOf(grid.CoordOf(i)) == i);
    }
    CHECK(grid.IndexOf(TileCoord{2, 1}) == 6);
    CHECK(grid.IndexOf(TileCoord{4, 0}) == 0xFFFFFFFFu);
    CHECK(grid.CoordOf(8) == TileCoord{-1, -1});
    // A world that is exactly a number of tiles does not get an extra one.
    CHECK(Grid(20.0f, 10.0f).TilesX() == 2);
    CHECK(Grid(20.0f, 10.0f).TilesZ() == 1);
}

TEST_CASE("TileGrid: bad worlds and sizes are refused", "[nav][tiles]")
{
    TileGrid grid;
    const f32 nan = Limits<f32>::QuietNaN();
    CHECK(TileGrid::Create(Aabb::Empty(), Desc(), &grid) == Status::InvalidParam);
    CHECK(TileGrid::Create(Aabb::FromMinMax(Vec3(nan, 0, 0), Vec3(1, 1, 1)), Desc(), &grid) == Status::InvalidParam);
    CHECK(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(2e6f, 1, 1)), Desc(), &grid) == Status::InvalidParam);
    TileGridDesc d = Desc();
    d.cell_size = 0.0f;
    CHECK(TileGrid::Create(World(10, 10), d, &grid) == Status::InvalidParam);
    d = Desc();
    d.cell_height = nan;
    CHECK(TileGrid::Create(World(10, 10), d, &grid) == Status::InvalidParam);
    d = Desc();
    d.tile_cells = 7;
    CHECK(TileGrid::Create(World(10, 10), d, &grid) == Status::InvalidParam);
    d.tile_cells = 513;
    CHECK(TileGrid::Create(World(10, 10), d, &grid) == Status::InvalidParam);
    d = Desc();
    d.border_cells = 65;
    CHECK(TileGrid::Create(World(10, 10), d, &grid) == Status::InvalidParam);
    // Too many tiles: 1,000 km at 3 m tiles is 333,334 on a side.
    d = Desc();
    d.cell_size = 0.01f;
    d.tile_cells = 8;
    CHECK(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(900000, 1, 900000)), d, &grid) == Status::Budget);
    CHECK(grid.TileCount() == 0);  // a failure leaves it empty
}

TEST_CASE("TileGrid: the tiles a box touches are those whose build bounds it overlaps", "[nav][tiles]")
{
    const TileGrid grid = Grid(40.0f, 30.0f);  // 4 by 3 tiles of 10 m, a 2 m border
    Vector<TileCoord> out;
    // Deep inside one tile: that tile only.
    grid.TilesTouching(Aabb::FromMinMax(Vec3(14, 0, 14), Vec3(16, 1, 16)), &out);
    REQUIRE(out.Size() == 1);
    CHECK(out[0] == TileCoord{1, 1});
    // Near the edge between two tiles: within the border of the next one, which must be rebuilt too.
    grid.TilesTouching(Aabb::FromMinMax(Vec3(18.5f, 0, 14), Vec3(19, 1, 16)), &out);
    REQUIRE(out.Size() == 2);
    CHECK(out[0] == TileCoord{1, 1});
    CHECK(out[1] == TileCoord{2, 1});
    // A corner: four tiles, rows first.
    grid.TilesTouching(Aabb::FromMinMax(Vec3(19.5f, 0, 19.5f), Vec3(20.5f, 1, 20.5f)), &out);
    REQUIRE(out.Size() == 4);
    CHECK(out[0] == TileCoord{1, 1});
    CHECK(out[1] == TileCoord{2, 1});
    CHECK(out[2] == TileCoord{1, 2});
    CHECK(out[3] == TileCoord{2, 2});
    // Everything, nothing and the unusual.
    grid.TilesTouching(Aabb::FromMinMax(Vec3(-100, 0, -100), Vec3(100, 1, 100)), &out);
    CHECK(out.Size() == 12);
    grid.TilesTouching(Aabb::FromMinMax(Vec3(100, 0, 100), Vec3(110, 1, 110)), &out);
    CHECK(out.Size() == 0);
    grid.TilesTouching(Aabb::FromMinMax(Vec3(-5, 0, 0), Vec3(-3, 1, 1)), &out);
    CHECK(out.Size() == 0);  // beyond the border of the first column
    grid.TilesTouching(Aabb::FromMinMax(Vec3(-1.5f, 0, 0), Vec3(-1, 1, 1)), &out);
    CHECK(out.Size() == 1);  // inside it
    grid.TilesTouching(Aabb::Empty(), &out);
    CHECK(out.Size() == 0);
    grid.TilesTouching(Aabb::FromMinMax(Vec3(Limits<f32>::QuietNaN(), 0, 0), Vec3(1, 1, 1)), &out);
    CHECK(out.Size() == 0);
    TileGrid empty;
    empty.TilesTouching(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(1, 1, 1)), &out);
    CHECK(out.Size() == 0);
}

TEST_CASE("BinTriangles: a quad across four tiles lands in each, in order", "[nav][tiles]")
{
    const TileGrid grid = Grid(20.0f, 20.0f);  // 2 by 2 tiles of 10 m, a 2 m border
    TriangleSet set;
    // A quad from (8, 8) to (12, 12): two triangles, both reaching all four tiles.
    REQUIRE(set.Add(Vec3(8, 0, 8), Vec3(8, 0, 12), Vec3(12, 0, 12), kAreaGround, 0, 0) == Status::Ok);
    REQUIRE(set.Add(Vec3(8, 0, 8), Vec3(12, 0, 12), Vec3(12, 0, 8), kAreaGround, 0, 1) == Status::Ok);
    // A small triangle deep in the first tile.
    REQUIRE(set.Add(Vec3(1, 0, 1), Vec3(1, 0, 2), Vec3(2, 0, 1), kAreaGround, 1, 0) == Status::Ok);
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    CHECK(bins.TileCount() == 4);
    for (u32 tile = 0; tile < 4; ++tile)
    {
        const Span<const u32> list = bins.Triangles(tile);
        REQUIRE(list.Size() >= 2);
        CHECK(list[0] == 0);
        CHECK(list[1] == 1);
    }
    CHECK(bins.Triangles(0).Size() == 3);
    CHECK(bins.Triangles(0)[2] == 2);  // source 1 after source 0
    CHECK(bins.Triangles(1).Size() == 2);
    CHECK(bins.Triangles(99).Size() == 0);
    CHECK(bins.EntryCount() == 9);
}

TEST_CASE("BinTriangles: a staircase and a terrain patch bin as a brute-force test says", "[nav][tiles]")
{
    const TileGrid grid = Grid(60.0f, 40.0f);
    TriangleSet set;
    // Steps rising along X, each a flat quad of 1.5 by 30 m and a riser.
    u32 index = 0;
    for (u32 s = 0; s < 40; ++s)
    {
        const f32 x = static_cast<f32>(s) * 1.5f;
        const f32 y = static_cast<f32>(s) * 0.2f;
        REQUIRE(set.Add(Vec3(x, y, 5), Vec3(x, y, 35), Vec3(x + 1.5f, y, 35), kAreaGround, 0, index++) == Status::Ok);
        REQUIRE(set.Add(Vec3(x, y, 5), Vec3(x + 1.5f, y, 35), Vec3(x + 1.5f, y, 5), kAreaGround, 0, index++) ==
                Status::Ok);
    }
    TileBins bins;
    REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
    for (u32 tile = 0; tile < grid.TileCount(); ++tile)
    {
        const Aabb build = grid.BuildBounds(grid.CoordOf(tile));
        Vector<u32> expect;
        for (u32 t = 0; t < set.Count(); ++t)
        {
            if (Overlap(BoxOf(set.At(t)), build))
            {
                expect.Push(t);
            }
        }
        const Span<const u32> got = bins.Triangles(tile);
        REQUIRE(got.Size() == expect.Size());
        for (usize k = 0; k < expect.Size(); ++k)
        {
            CHECK(got[k] == expect[k]);
        }
    }
}

TEST_CASE("BinTriangles: the bins are the same for any number of threads", "[nav][tiles]")
{
    const TileGrid grid = Grid(100.0f, 100.0f);
    renderer::MeshData plane;
    REQUIRE(renderer::MakePlaneMesh(96.0f, 96.0f, 100, 100, &plane) == nullptr);  // 20,000 triangles: five blocks
    TriangleSet set;
    for (u32 t = 0; t < plane.IndexCount() / 3; ++t)
    {
        Vec3 c[3];
        for (u32 k = 0; k < 3; ++k)
        {
            const f32* p = plane.PositionAt(plane.IndexAt(t * 3 + k));
            c[k] = Vec3(p[0] + 50.0f, p[1], p[2] + 50.0f);
        }
        REQUIRE(set.Add(c[0], c[1], c[2], kAreaGround, t % 3, t) == Status::Ok);
    }
    REQUIRE(set.Count() > 4096 * 4);
    TileBins serial;
    REQUIRE(BinTriangles(grid, set, nullptr, &serial) == Status::Ok);
    for (const u32 threads : {1u, 2u, 4u, 16u})
    {
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        TileBins bins;
        REQUIRE(BinTriangles(grid, set, &scheduler, &bins) == Status::Ok);
        REQUIRE(bins.EntryCount() == serial.EntryCount());
        for (u32 tile = 0; tile < grid.TileCount(); ++tile)
        {
            const Span<const u32> a = serial.Triangles(tile);
            const Span<const u32> b = bins.Triangles(tile);
            REQUIRE(a.Size() == b.Size());
            for (usize k = 0; k < a.Size(); ++k)
            {
                REQUIRE(a[k] == b[k]);
            }
        }
    }
    // The order inside a tile is by source, then index.
    for (u32 tile = 0; tile < grid.TileCount(); ++tile)
    {
        const Span<const u32> list = serial.Triangles(tile);
        for (usize k = 1; k < list.Size(); ++k)
        {
            const SourceTriangle& a = set.At(list[k - 1]);
            const SourceTriangle& b = set.At(list[k]);
            REQUIRE((a.source < b.source || (a.source == b.source && a.index < b.index)));
        }
    }
}

TEST_CASE("BinTriangles: an empty grid is refused and triangles outside the grid land nowhere", "[nav][tiles]")
{
    TriangleSet set;
    REQUIRE(set.Add(Vec3(500, 0, 500), Vec3(500, 0, 501), Vec3(501, 0, 500), kAreaGround, 0, 0) == Status::Ok);
    TileBins bins;
    CHECK(BinTriangles(TileGrid(), set, nullptr, &bins) == Status::InvalidParam);
    CHECK(bins.TileCount() == 0);
    REQUIRE(BinTriangles(Grid(20, 20), set, nullptr, &bins) == Status::Ok);
    CHECK(bins.EntryCount() == 0);
    CHECK(bins.TileCount() == 4);
    TriangleSet none;
    REQUIRE(BinTriangles(Grid(20, 20), none, nullptr, &bins) == Status::Ok);
    CHECK(bins.EntryCount() == 0);
}

TEST_CASE("BinTriangles: more entries than the budget is refused before they are made", "[nav][tiles]")
{
    const TileGrid grid = Grid(100.0f, 100.0f);  // 100 tiles
    TriangleSet set;
    REQUIRE(set.Add(Vec3(-5, 0, -5), Vec3(-5, 0, 105), Vec3(105, 0, -5), kAreaGround, 0, 0) == Status::Ok);
    REQUIRE(set.Add(Vec3(105, 0, 105), Vec3(-5, 0, 105), Vec3(105, 0, -5), kAreaGround, 0, 1) == Status::Ok);
    TileBins bins;
    CHECK(BinTriangles(grid, set, nullptr, &bins, 50) == Status::Budget);  // 100 + 100 entries wanted
    CHECK(bins.EntryCount() == 0);
    CHECK(BinTriangles(grid, set, nullptr, &bins, 200) == Status::Ok);
    CHECK(bins.EntryCount() == 200);
}
