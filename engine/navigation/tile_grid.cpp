#include "navigation/tile_grid.h"

#include "algorithm.h"
#include "jobs/parallel_for.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "sync/atomic.h"

namespace vse::nav
{

namespace
{

constexpr u32 kBlockTriangles = 4096;
constexpr u32 kMaxSide = 65535;

bool GridInRange(f32 v, f32 lo, f32 hi)
{
    return IsFinite(v) && v >= lo && v <= hi;
}

struct Entry
{
    u32 tile;
    u32 triangle;
};

struct BlockWork
{
    const TileGrid* grid;
    const TriangleSet* triangles;
    Vector<Vector<Entry>>* blocks;
    u32 count;
    u32 max_entries;
    Atomic<u64> reserved;  // entries counted so far, over every block: the budget is checked before they are made
    Atomic<bool> over;
};

// The tile columns or rows whose build range overlaps [lo, hi] along one axis: first and last index, clamped; false
// when none does.
bool Range(f64 lo, f64 hi, f64 origin, f64 width, f64 border, u32 tiles, u32* first, u32* last)
{
    const f64 a = Ceil((lo - origin - border) / width) - 1.0;
    const f64 b = Floor((hi - origin + border) / width);
    if (b < 0.0 || a > static_cast<f64>(tiles - 1))
    {
        return false;
    }
    *first = a < 0.0 ? 0u : static_cast<u32>(a);
    *last = b > static_cast<f64>(tiles - 1) ? tiles - 1 : static_cast<u32>(b);
    return *first <= *last;
}

void BinBlocks(void* user, usize begin, usize end)
{
    BlockWork& work = *static_cast<BlockWork*>(user);
    const TileGrid& grid = *work.grid;
    const TriangleSet& triangles = *work.triangles;
    const f64 width = grid.TileWidth();
    const f64 border = grid.BorderWidth();
    // The grid's origin is the minimum corner of tile (0, 0): its bounds say so.
    const Aabb first_tile = grid.TileBounds(TileCoord{0, 0});
    const f64 ox = first_tile.min.x;
    const f64 oz = first_tile.min.z;
    for (usize block = begin; block < end; ++block)
    {
        Vector<Entry>& list = (*work.blocks)[block];
        const u32 from = static_cast<u32>(block) * kBlockTriangles;
        const u32 to = from + kBlockTriangles < work.count ? from + kBlockTriangles : work.count;
        for (u32 t = from; t < to; ++t)
        {
            const SourceTriangle& tri = triangles.At(t);
            const f64 lo_x = Min(tri.a.x, Min(tri.b.x, tri.c.x));
            const f64 hi_x = Max(tri.a.x, Max(tri.b.x, tri.c.x));
            const f64 lo_z = Min(tri.a.z, Min(tri.b.z, tri.c.z));
            const f64 hi_z = Max(tri.a.z, Max(tri.b.z, tri.c.z));
            u32 x0 = 0;
            u32 x1 = 0;
            u32 z0 = 0;
            u32 z1 = 0;
            if (!Range(lo_x, hi_x, ox, width, border, grid.TilesX(), &x0, &x1) ||
                !Range(lo_z, hi_z, oz, width, border, grid.TilesZ(), &z0, &z1))
            {
                continue;
            }
            const u64 span = static_cast<u64>(x1 - x0 + 1) * (z1 - z0 + 1);
            if (work.reserved.FetchAdd(span, MemoryOrder::Relaxed) + span > work.max_entries)
            {
                work.over.Store(true, MemoryOrder::Relaxed);
                return;
            }
            for (u32 z = z0; z <= z1; ++z)
            {
                for (u32 x = x0; x <= x1; ++x)
                {
                    list.Push(Entry{z * grid.TilesX() + x, t});
                }
            }
        }
    }
}

}  // namespace

Status TileGrid::Create(const Aabb& world, const TileGridDesc& desc, TileGrid* out)
{
    *out = TileGrid();
    if (!GridInRange(desc.cell_size, 0.01f, 100.0f) || !GridInRange(desc.cell_height, 0.01f, 100.0f) ||
        desc.tile_cells < 8 || desc.tile_cells > 512 || desc.border_cells > 64)
    {
        return Status::InvalidParam;
    }
    if (world.IsEmpty() || !IsFinitePoint(world.min) || !IsFinitePoint(world.max) ||
        Abs(world.min.x) > kMaxWorldCoordinate || Abs(world.min.z) > kMaxWorldCoordinate ||
        Abs(world.max.x) > kMaxWorldCoordinate || Abs(world.max.z) > kMaxWorldCoordinate ||
        Abs(world.min.y) > kMaxWorldCoordinate || Abs(world.max.y) > kMaxWorldCoordinate)
    {
        return Status::InvalidParam;
    }
    TileGrid grid;
    grid.desc_ = desc;
    grid.width_ = static_cast<f32>(desc.tile_cells) * desc.cell_size;
    grid.border_ = static_cast<f32>(desc.border_cells) * desc.cell_size;
    grid.origin_x_ = world.min.x;
    grid.origin_z_ = world.min.z;
    grid.min_y_ = world.min.y;
    grid.max_y_ = world.max.y;
    const f64 columns = Ceil((static_cast<f64>(world.max.x) - static_cast<f64>(world.min.x)) / grid.width_);
    const f64 rows = Ceil((static_cast<f64>(world.max.z) - static_cast<f64>(world.min.z)) / grid.width_);
    grid.tiles_x_ = columns < 1.0 ? 1u : (columns > kMaxSide ? kMaxSide + 1 : static_cast<u32>(columns));
    grid.tiles_z_ = rows < 1.0 ? 1u : (rows > kMaxSide ? kMaxSide + 1 : static_cast<u32>(rows));
    if (grid.tiles_x_ > kMaxSide || grid.tiles_z_ > kMaxSide ||
        static_cast<u64>(grid.tiles_x_) * grid.tiles_z_ > kMaxTiles)
    {
        return Status::Budget;
    }
    *out = grid;
    return Status::Ok;
}

TileCoord TileGrid::CoordOf(u32 index) const
{
    if (index >= TileCount())
    {
        return TileCoord{-1, -1};
    }
    return TileCoord{static_cast<i32>(index % tiles_x_), static_cast<i32>(index / tiles_x_)};
}

Aabb TileGrid::TileBounds(TileCoord tile) const
{
    if (!Contains(tile))
    {
        return Aabb::Empty();
    }
    const f32 x = origin_x_ + static_cast<f32>(tile.x) * width_;
    const f32 z = origin_z_ + static_cast<f32>(tile.z) * width_;
    return Aabb::FromMinMax(Vec3(x, min_y_, z), Vec3(x + width_, max_y_, z + width_));
}

Aabb TileGrid::BuildBounds(TileCoord tile) const
{
    if (!Contains(tile))
    {
        return Aabb::Empty();
    }
    const Aabb t = TileBounds(tile);
    return Aabb::FromMinMax(Vec3(t.min.x - border_, t.min.y, t.min.z - border_),
                            Vec3(t.max.x + border_, t.max.y, t.max.z + border_));
}

void TileGrid::TilesTouching(const Aabb& box, Vector<TileCoord>* out) const
{
    out->Clear();
    if (TileCount() == 0 || box.IsEmpty() || !IsFinitePoint(box.min) || !IsFinitePoint(box.max))
    {
        return;
    }
    u32 x0 = 0;
    u32 x1 = 0;
    u32 z0 = 0;
    u32 z1 = 0;
    if (!Range(box.min.x, box.max.x, origin_x_, width_, border_, tiles_x_, &x0, &x1) ||
        !Range(box.min.z, box.max.z, origin_z_, width_, border_, tiles_z_, &z0, &z1))
    {
        return;
    }
    for (u32 z = z0; z <= z1; ++z)
    {
        for (u32 x = x0; x <= x1; ++x)
        {
            out->Push(TileCoord{static_cast<i32>(x), static_cast<i32>(z)});
        }
    }
}

Span<const u32> TileBins::Triangles(u32 tile) const
{
    if (tile >= tile_count_)
    {
        return Span<const u32>();
    }
    return Span<const u32>(entries_.Data() + offsets_[tile], offsets_[tile + 1] - offsets_[tile]);
}

Status BinTriangles(const TileGrid& grid, const TriangleSet& triangles, jobs::Scheduler* scheduler, TileBins* out,
                    u32 max_entries)
{
    *out = TileBins();
    if (grid.TileCount() == 0)
    {
        return Status::InvalidParam;
    }
    const u32 count = triangles.Count();
    const u32 blocks = (count + kBlockTriangles - 1) / kBlockTriangles;
    Vector<Vector<Entry>> lists;
    lists.Resize(blocks);
    BlockWork work{&grid, &triangles, &lists, count, max_entries, Atomic<u64>(0), Atomic<bool>(false)};
    if (scheduler == nullptr || blocks <= 1)
    {
        BinBlocks(&work, 0, blocks);
    }
    else
    {
        jobs::ParallelForBlocking(*scheduler, blocks, 1, &BinBlocks, &work);
    }
    if (work.over.Load(MemoryOrder::Relaxed))
    {
        return Status::Budget;
    }
    u64 total = 0;
    for (u32 b = 0; b < blocks; ++b)
    {
        total += lists[b].Size();
    }
    // Join in block order: counting sort by tile, each tile keeping the order of the lists.
    const u32 tiles = grid.TileCount();
    TileBins bins;
    bins.tile_count_ = tiles;
    bins.offsets_.Resize(tiles + 1);
    for (u32 i = 0; i <= tiles; ++i)
    {
        bins.offsets_[i] = 0;
    }
    for (u32 b = 0; b < blocks; ++b)
    {
        for (const Entry& e : lists[b])
        {
            ++bins.offsets_[e.tile + 1];
        }
    }
    for (u32 i = 0; i < tiles; ++i)
    {
        bins.offsets_[i + 1] += bins.offsets_[i];
    }
    bins.entries_.Resize(static_cast<usize>(total));
    Vector<u32> fill;
    fill.Resize(tiles);
    for (u32 i = 0; i < tiles; ++i)
    {
        fill[i] = bins.offsets_[i];
    }
    for (u32 b = 0; b < blocks; ++b)
    {
        for (const Entry& e : lists[b])
        {
            bins.entries_[fill[e.tile]++] = e.triangle;
        }
    }
    // Inside a tile: by source, then by index in the source, then by place in the set (a total order, so the sort
    // needs no stability).
    for (u32 i = 0; i < tiles; ++i)
    {
        u32* first = bins.entries_.Data() + bins.offsets_[i];
        const usize n = bins.offsets_[i + 1] - bins.offsets_[i];
        const auto before = [&triangles](u32 a, u32 b)
        {
            const SourceTriangle& ta = triangles.At(a);
            const SourceTriangle& tb = triangles.At(b);
            if (ta.source != tb.source)
            {
                return ta.source < tb.source;
            }
            if (ta.index != tb.index)
            {
                return ta.index < tb.index;
            }
            return a < b;
        };
        bool sorted = true;
        for (usize k = 1; k < n && sorted; ++k)
        {
            sorted = !before(first[k], first[k - 1]);
        }
        if (!sorted)
        {
            Sort(Span<u32>(first, n), before);
        }
    }
    *out = Move(bins);
    return Status::Ok;
}

}  // namespace vse::nav
