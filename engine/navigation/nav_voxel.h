#pragma once

// The solid height field of one tile: the first stage of a bake. Triangles become spans of solid voxels per column, by
// exact integer clipping, and the spans that an agent can stand on are marked.

#include "containers/span.h"
#include "containers/vector.h"
#include "navigation/nav_geometry.h"
#include "navigation/nav_types.h"
#include "navigation/status.h"
#include "navigation/tile_grid.h"
#include "types.h"

namespace vse::nav
{

/// How many sub-steps one voxel is cut into when positions are quantised: a vertex is rounded to 1/16 of a cell on the
/// ground plane and to 1/16 of a cell height upward. Every later step of the voxel stage is integer arithmetic.
inline constexpr u32 kVoxelSubsteps = 16;

/// The tallest field a tile can hold, in voxels: heights are 16-bit.
inline constexpr u32 kMaxVoxelHeight = 65535;

/// The default most spans one tile may hold (about 100 MB), past which `Rasterize` answers `Budget`.
inline constexpr u32 kDefaultMaxSpans = 8u * 1024u * 1024u;

/// A run of solid voxels in one column: voxels `min` up to `max` (exclusive of `max`; `max` is the height of the top
/// surface in voxels), and the area of that top surface (`kAreaNotWalkable` when nobody can stand on it).
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct SolidSpan
{
    u16 min = 0;   ///< The lowest voxel of the run.
    u16 max = 0;   ///< One above the highest voxel of the run: the height of the top surface.
    u8 area = 0;   ///< The area of the top surface: `kAreaNotWalkable` or a walkable area.
    u32 next = 0;  ///< The next span up in the column, or `kNoSpan`.
};

/// The index that ends a column's chain.
inline constexpr u32 kNoSpan = 0xFFFFFFFFu;

/// The spans of one tile and its border, a grid of columns each holding its spans from the bottom up.
///
/// The lattice is counted from the grid's origin, so two tiles (and two tile widths) that see the same triangle make
/// the same spans in the cells they share. A vertex is rounded to the nearest 1/16 of a cell (`kVoxelSubsteps`) once,
/// from its position relative to the grid origin in double precision with `-`, `/`, and floor only; then a triangle is
/// cut against the cell columns by integer interpolation that rounds toward minus infinity, and its span in a column
/// runs from the floor of its lowest cut vertex to the ceiling of its highest (at least one voxel). Spans in a column
/// that touch or overlap merge into one; the merged area is the larger of the two when their tops are within the climb
/// of the agent (else the area of the higher top).
///
/// - Thread-safety: thread-compatible; separate fields are independent.
/// - Ownership: owns its spans.
class SolidHeightField
{
public:
    /// Makes an empty field.
    ///
    /// - Fails: never.
    SolidHeightField() = default;

    /// Makes the empty field of one tile for an agent type.
    ///
    /// - Param grid: the tiles; not empty.
    /// - Param tile: a tile of the grid.
    /// - Param agent: the agent the surfaces are marked for; valid (`Validate`).
    /// - Param max_spans: the most spans the field may hold; zero means one.
    /// - Param out: receives the field; not null; left empty on a failure.
    /// - Returns: `Ok`; `InvalidParam` for an empty grid, a tile outside it or an invalid agent; `Budget` when the
    /// world
    ///   is taller than `kMaxVoxelHeight` voxels.
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: as the return says.
    static Status Create(const TileGrid& grid, TileCoord tile, const AgentType& agent, u32 max_spans,
                         SolidHeightField* out);

    /// Voxelizes triangles into the field. A triangle that faces up within the agent's slope keeps its own area; any
    /// other triangle makes solid voxels that are not walkable. Triangles run in the order given, which decides how
    /// areas merge.
    ///
    /// - Param triangles: the set the indices point into.
    /// - Param indices: which triangles to voxelize (a tile's bin).
    /// - Returns: `Ok`; `InvalidParam` for an index outside the set; `Budget` when the field would hold more than its
    ///   limit of spans (what was added stays).
    /// - Ownership: both arguments are read during the call only.
    /// - Fails: as the return says.
    Status Rasterize(const TriangleSet& triangles, Span<const u32> indices);

    /// Makes a span walkable that is solid right above a walkable one when it is no more than the climb higher: a low
    /// curb or a stair edge the agent steps over. Run before `FilterLedges`.
    ///
    /// - Fails: never.
    void FilterLowHangingObstacles();

    /// Clears the walkable mark of a span at a ledge: one with a neighbour column that drops by more than the climb, or
    /// whose neighbours reachable within the climb differ by more than the climb. A column beyond the field's edge
    /// counts as a drop.
    ///
    /// - Fails: never.
    void FilterLedges();

    /// Clears the walkable mark of a span with less headroom than the agent's height.
    ///
    /// - Fails: never.
    void FilterLowHeadroom();

    /// Returns the width of the field in columns (the tile plus the border on both sides).
    ///
    /// - Fails: never.
    u32 Width() const { return width_; }
    /// Returns the depth of the field in columns.
    ///
    /// - Fails: never.
    u32 Depth() const { return depth_; }
    /// Returns the height of the field in voxels.
    ///
    /// - Fails: never.
    u32 Height() const { return height_; }
    /// Returns the number of spans in the field.
    ///
    /// - Fails: never.
    u32 SpanCount() const { return live_; }
    /// Returns the world position of the lower corner of column (0, 0): the field starts there, one cell wide per
    /// column and `CellHeight()` tall per voxel.
    ///
    /// - Fails: never.
    Vec3 Origin() const { return world_min_; }
    /// Returns the width of a column in metres.
    ///
    /// - Fails: never.
    f32 CellSize() const { return cell_size_; }
    /// Returns the height of a voxel in metres.
    ///
    /// - Fails: never.
    f32 CellHeight() const { return cell_height_; }
    /// Returns the number of spans that are walkable.
    ///
    /// - Fails: never.
    u32 WalkableCount() const;
    /// Returns the climb in voxels: the agent's climb rounded down.
    ///
    /// - Fails: never.
    i32 ClimbVoxels() const { return climb_; }
    /// Returns the agent's height in voxels, rounded up.
    ///
    /// - Fails: never.
    i32 HeightVoxels() const { return agent_height_; }

    /// Returns the index of the lowest span of a column.
    ///
    /// - Param x: the column, below `Width()`.
    /// - Param z: the row, below `Depth()`.
    /// - Returns: the index, or `kNoSpan` for an empty column or a position outside the field.
    /// - Fails: never.
    u32 First(u32 x, u32 z) const
    {
        return x < width_ && z < depth_ ? heads_[static_cast<usize>(z) * width_ + x] : kNoSpan;
    }

    /// Returns a span.
    ///
    /// - Param index: from `First` or a span's `next`.
    /// - Returns: the span.
    /// - Aborts: `index` is not a span of the field.
    const SolidSpan& At(u32 index) const;

    /// Writes the field as text, one line per column that has spans: `x z: [min,max)a [min,max)a ...`, rows from the
    /// first, columns from the first. The tests compare it with stored text.
    ///
    /// - Param out: receives the characters (no terminator), replacing its contents; not null.
    /// - Ownership: `out` is written during the call.
    /// - Fails: never.
    void Dump(Vector<char>* out) const;

private:
    u32 AddSpan(u32 column, u32 min, u32 max, u8 area, Status* status);
    Status RasterizeOne(const SourceTriangle& triangle);

    u32 width_ = 0;
    u32 depth_ = 0;
    u32 height_ = 0;
    i32 climb_ = 0;
    i32 agent_height_ = 0;
    f32 slope_cos2_ = 0.0f;
    i64 lattice_x_ = 0;  // the field's first column, in substeps from the grid origin
    i64 lattice_z_ = 0;
    f64 origin_x_ = 0.0;
    f64 origin_y_ = 0.0;
    f64 origin_z_ = 0.0;
    f64 substep_xz_ = 1.0;
    f64 substep_y_ = 1.0;
    u32 max_spans_ = 1;
    Vec3 world_min_;
    f32 cell_size_ = 0.0f;
    f32 cell_height_ = 0.0f;
    u32 live_ = 0;
    u32 free_ = kNoSpan;
    Vector<u32> heads_;
    Vector<SolidSpan> spans_;
};

}  // namespace vse::nav
