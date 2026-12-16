#pragma once

//! The grid of tiles a world is cut into for baking, and the sorting of triangles into those tiles. A tile is a square
//! of `tile_cells` voxels on a side; its **build bounds** extend `border_cells` voxels past it on every side, so the
//! tiles on both sides of an edge read the same geometry there and agree on it (the agent radius and a margin of
//! voxels, set by the caller).

#include "containers/span.h"
#include "containers/vector.h"
#include "math/geometry.h"
#include "navigation/nav_geometry.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::jobs
{
class Scheduler;
}  // namespace vse::jobs

namespace vse::nav
{

/// The coordinates of a tile: columns along X and rows along Z from the grid's origin, counted from 0.
///
/// - Thread-safety: thread-compatible plain data.
struct TileCoord
{
    i32 x = 0;  ///< The column.
    i32 z = 0;  ///< The row.

    friend bool operator==(TileCoord a, TileCoord b) { return a.x == b.x && a.z == b.z; }
    friend bool operator!=(TileCoord a, TileCoord b) { return !(a == b); }
};

/// The sizes a grid is cut with.
///
/// - Thread-safety: thread-compatible plain data.
struct TileGridDesc
{
    f32 cell_size = 0.3f;    ///< The width of a voxel on the ground plane, in metres: 0.01 to 100.
    f32 cell_height = 0.2f;  ///< The height of a voxel, in metres: 0.01 to 100.
    u32 tile_cells = 64;     ///< The tile's width in voxels: 8 to 512.
    u32 border_cells = 5;    ///< The voxels the build bounds extend past the tile: 0 to 64 (the agent radius in
                             ///< voxels plus 3 is the usual choice).
};

/// The tiles that cover a world box.
///
/// - Thread-safety: thread-compatible; immutable after `Create`.
/// - Ownership: plain data.
class TileGrid
{
public:
    /// Makes an empty grid (no tiles).
    ///
    /// - Fails: never.
    TileGrid() = default;

    /// Cuts the box of a world into tiles, starting at the box's minimum corner on X and Z.
    ///
    /// - Param world: the box to cover; finite, not empty, and within `kMaxWorldCoordinate`.
    /// - Param desc: the sizes, within the ranges documented on `TileGridDesc`.
    /// - Param out: receives the grid; not null; left empty on a failure.
    /// - Returns: `Ok`, `InvalidParam` for a bad box or size, `Budget` when the box needs more than `kMaxTiles` tiles
    ///   or more than 65,535 on a side.
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: as the return says.
    static Status Create(const Aabb& world, const TileGridDesc& desc, TileGrid* out);

    /// Returns the number of tile columns.
    ///
    /// - Fails: never.
    u32 TilesX() const { return tiles_x_; }
    /// Returns the number of tile rows.
    ///
    /// - Fails: never.
    u32 TilesZ() const { return tiles_z_; }
    /// Returns the number of tiles.
    ///
    /// - Fails: never.
    u32 TileCount() const { return tiles_x_ * tiles_z_; }
    /// Returns the sizes the grid was cut with.
    ///
    /// - Fails: never.
    const TileGridDesc& Desc() const { return desc_; }
    /// Returns the width of a tile in metres.
    ///
    /// - Fails: never.
    f32 TileWidth() const { return width_; }
    /// Returns the width of the border in metres.
    ///
    /// - Fails: never.
    f32 BorderWidth() const { return border_; }

    /// Returns the minimum corner of the world the grid covers: the origin every tile's voxel lattice is counted from.
    ///
    /// - Fails: never.
    Vec3 Origin() const { return Vec3(origin_x_, min_y_, origin_z_); }
    /// Returns the top of the world the grid covers, in metres.
    ///
    /// - Fails: never.
    f32 MaxY() const { return max_y_; }

    /// Returns whether a coordinate is inside the grid.
    ///
    /// - Fails: never.
    bool Contains(TileCoord tile) const
    {
        return tile.x >= 0 && tile.z >= 0 && static_cast<u32>(tile.x) < tiles_x_ && static_cast<u32>(tile.z) < tiles_z_;
    }

    /// Returns the index of a tile (rows of columns: `z * TilesX() + x`).
    ///
    /// - Param tile: a coordinate inside the grid.
    /// - Returns: the index, or `0xFFFFFFFF` for a coordinate outside it.
    /// - Fails: never.
    u32 IndexOf(TileCoord tile) const
    {
        return Contains(tile) ? static_cast<u32>(tile.z) * tiles_x_ + tile.x : 0xFFFFFFFFu;
    }

    /// Returns the coordinate of a tile index.
    ///
    /// - Param index: below `TileCount()`.
    /// - Returns: the coordinate, or (-1, -1) for an index out of range.
    /// - Fails: never.
    TileCoord CoordOf(u32 index) const;

    /// Returns the box of a tile (its ground square, over the world's whole height).
    ///
    /// - Param tile: a coordinate inside the grid.
    /// - Returns: the box; empty for a coordinate outside the grid.
    /// - Fails: never.
    Aabb TileBounds(TileCoord tile) const;

    /// Returns the box a tile is built from: its ground square plus the border on every side, over the world's whole
    /// height.
    ///
    /// - Param tile: a coordinate inside the grid.
    /// - Returns: the box; empty for a coordinate outside the grid.
    /// - Fails: never.
    Aabb BuildBounds(TileCoord tile) const;

    /// Lists the tiles whose build bounds a box overlaps, rows first (by `z`, then `x`): the tiles to rebuild when
    /// something inside the box changes.
    ///
    /// - Param box: the changed region; a box that is empty or not finite touches nothing.
    /// - Param out: receives the coordinates, replacing its contents; not null.
    /// - Ownership: `out` is written during the call.
    /// - Fails: never.
    void TilesTouching(const Aabb& box, Vector<TileCoord>* out) const;

private:
    TileGridDesc desc_;
    f32 origin_x_ = 0.0f;
    f32 origin_z_ = 0.0f;
    f32 min_y_ = 0.0f;
    f32 max_y_ = 0.0f;
    f32 width_ = 0.0f;
    f32 border_ = 0.0f;
    u32 tiles_x_ = 0;
    u32 tiles_z_ = 0;
};

/// The default entry budget of `BinTriangles`: 2^26, about half a gigabyte of entries.
constexpr u32 kDefaultMaxBinEntries = 1u << 26;

/// The triangles of a `TriangleSet` sorted into the tiles whose build bounds their boxes overlap.
///
/// A triangle that reaches several tiles is in each of them. Inside a tile the triangles run in the order of their
/// source and index (then of their place in the set), whatever the number of threads that did the sorting.
///
/// - Thread-safety: thread-compatible; immutable after `BinTriangles`.
/// - Ownership: owns the lists; the triangles are indices into the `TriangleSet` it was made from.
class TileBins
{
public:
    /// Returns the number of tiles of the grid.
    ///
    /// - Fails: never.
    u32 TileCount() const { return tile_count_; }

    /// Returns the triangles of a tile as indices into the set, in the order described on the class.
    ///
    /// - Param tile: a tile index below `TileCount()`.
    /// - Returns: the indices; an empty span for an index out of range.
    /// - Fails: never.
    Span<const u32> Triangles(u32 tile) const;

    /// Returns the number of entries over all tiles (a triangle in three tiles counts three).
    ///
    /// - Fails: never.
    u32 EntryCount() const { return static_cast<u32>(entries_.Size()); }

private:
    friend Status BinTriangles(const TileGrid&, const TriangleSet&, jobs::Scheduler*, TileBins*, u32);

    u32 tile_count_ = 0;
    Vector<u32> offsets_;  // tile_count_ + 1 entries
    Vector<u32> entries_;
};

/// Sorts triangles into tiles.
///
/// The work is split into fixed blocks of triangles that each write only their own list, and the lists are joined in
/// block order, so the result is the same for any scheduler, any number of threads and no scheduler at all.
///
/// - Param grid: the tiles.
/// - Param triangles: the triangles to sort.
/// - Param scheduler: the job scheduler to run the blocks on, or null to run them on the calling thread. Called from
///   the scheduler's main participant outside any job when not null.
/// - Param out: receives the bins; not null.
/// - Param max_entries: the most entries (a triangle in three tiles is three) to make; the count is reserved before
///   any entry is made, so a few huge triangles over a fine grid are refused, not allocated.
/// - Returns: `Ok`, `InvalidParam` for an empty grid, or `Budget` when the entries would pass `max_entries`.
/// - Aborts: `scheduler` is given and the caller is not its main participant outside a job.
/// - Ownership: nothing is kept past the call but the output.
/// - Fails: as the return says; `out` is left empty.
Status BinTriangles(const TileGrid& grid, const TriangleSet& triangles, jobs::Scheduler* scheduler, TileBins* out,
                    u32 max_entries = kDefaultMaxBinEntries);

}  // namespace vse::nav
