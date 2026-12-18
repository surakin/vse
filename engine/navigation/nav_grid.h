#pragma once

//! Navigation over a grid of cells, for tile maps and 2D games: the same areas, flags, filters and statuses as the mesh
//! queries, with A*, an optional jump point search, line-of-sight smoothing and flow fields. A grid lies on the ground
//! plane: cell `(x, y)` is the square of side `cell_size` whose corner nearest the origin is
//! `(origin.x + x * cell_size, origin.z + y * cell_size)`. Like the rest of the module it uses `+ - * /` and `Sqrt`
//! only, so paths are the same on every machine.

#include "containers/span.h"
#include "containers/vector.h"
#include "math/vector.h"
#include "navigation/nav_types.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// A cell of a grid.
///
/// - Thread-safety: thread-compatible plain data.
struct GridCell
{
    i32 x = 0;  ///< Column.
    i32 y = 0;  ///< Row.

    /// Returns whether two cells are the same.
    ///
    /// - Fails: never.
    bool operator==(const GridCell& o) const { return x == o.x && y == o.y; }
};

/// Which cells a step may leave and enter.
enum class GridNeighbors : u8
{
    Four = 0,  ///< Up, down, left and right.
    Eight = 1  ///< Those and the four diagonals.
};

/// Whether a diagonal step may pass the corner of a blocked cell.
enum class GridCorners : u8
{
    Never = 0,    ///< Both cells beside the step must be passable.
    OneSide = 1,  ///< At least one of them must be passable.
    Always = 2    ///< Neither is looked at.
};

/// The shape and rules of a grid.
///
/// - Thread-safety: thread-compatible plain data.
struct GridConfig
{
    u32 width = 0;                                   ///< Cells per row, 1 to 8192.
    u32 height = 0;                                  ///< Rows, 1 to 8192.
    f32 cell_size = 1.0f;                            ///< Side of a cell in metres: finite, above 0.
    Vec3 origin = Vec3(0.0f, 0.0f, 0.0f);            ///< The corner of cell (0, 0); `y` is the height of the plane.
    GridNeighbors neighbors = GridNeighbors::Eight;  ///< The steps an agent takes.
    GridCorners corners = GridCorners::Never;        ///< The rule for diagonal steps.
};

/// The size of the square block of cells that has one generation counter.
inline constexpr u32 kGridRegionSize = 16;

/// A rectangle of cells, each with an area and flags. A new cell is `kAreaGround` with `kFlagWalk`.
///
/// Changing a cell is O(1): it bumps the counter of the 16 by 16 block the cell lies in, which `GridPath::IsCurrent`
/// reads, so a path through a changed block is found out of date without anything being rebuilt.
///
/// - Thread-safety: thread-compatible; queries only read it, and a change must not run beside one.
/// - Ownership: owns its cells.
class GridMap
{
public:
    /// Makes a grid of ground cells.
    ///
    /// - Param config: the shape; checked by `Validate`.
    /// - Returns: `Ok`, or `InvalidParam` (the grid is then empty).
    /// - Fails: `InvalidParam` as `Validate` says.
    Status Create(const GridConfig& config);

    /// Makes a grid from a layer of bytes, one per cell, row by row: 0 is blocked (`kAreaNotWalkable`), any other
    /// value is the cell's area and its flags are `kFlagWalk`.
    ///
    /// - Param config: the shape.
    /// - Param cells: exactly `width * height` bytes; copied.
    /// - Returns: `Ok`, or `InvalidParam` for a bad shape or a size that does not fit (the grid is then empty).
    /// - Ownership: the bytes are copied.
    /// - Fails: `InvalidParam` as above.
    Status CreateFromBytes(const GridConfig& config, Span<const u8> cells);

    /// Checks a shape.
    ///
    /// - Returns: `Ok`, or `InvalidParam` for a size outside 1 to 8192, a cell size that is not finite and above 0, an
    ///   origin that is not finite, or a rule that is not known.
    /// - Fails: `InvalidParam` as above.
    static Status Validate(const GridConfig& config);

    /// Returns the shape.
    ///
    /// - Fails: never.
    const GridConfig& Config() const { return config_; }
    /// Returns whether a cell lies in the grid.
    ///
    /// - Fails: never.
    bool InBounds(i32 x, i32 y) const
    {
        return x >= 0 && y >= 0 && static_cast<u32>(x) < config_.width && static_cast<u32>(y) < config_.height;
    }
    /// Returns the area of a cell.
    ///
    /// - Param x: column, in the grid.
    /// - Param y: row, in the grid.
    /// - Returns: the area; `kAreaNotWalkable` for a cell outside the grid.
    /// - Fails: never.
    AreaId Area(i32 x, i32 y) const { return InBounds(x, y) ? area_[Index(x, y)] : kAreaNotWalkable; }
    /// Returns the flags of a cell (0 outside the grid).
    ///
    /// - Fails: never.
    u16 Flags(i32 x, i32 y) const { return InBounds(x, y) ? flags_[Index(x, y)] : static_cast<u16>(0); }
    /// Returns whether a filter may use a cell.
    ///
    /// - Fails: never.
    bool Passable(i32 x, i32 y, const Filter& filter) const
    {
        return InBounds(x, y) && area_[Index(x, y)] != kAreaNotWalkable && filter.Passes(flags_[Index(x, y)]);
    }

    /// Sets the area and flags of a cell; the generation of its block goes up when something changed.
    ///
    /// - Param x: column.
    /// - Param y: row.
    /// - Param area: below `kMaxAreas`; `kAreaNotWalkable` blocks the cell.
    /// - Param flags: the cell's flags.
    /// - Returns: `Ok`, or `InvalidParam` for a cell outside the grid or an area out of range.
    /// - Fails: `InvalidParam` as above; nothing changes.
    Status SetCell(i32 x, i32 y, AreaId area, u16 flags = kFlagWalk);
    /// Blocks or opens a cell: opening gives it `kAreaGround` and `kFlagWalk` when it was blocked.
    ///
    /// - Returns: as `SetCell`.
    /// - Fails: as `SetCell`.
    Status SetBlocked(i32 x, i32 y, bool blocked);

    /// Returns the generation of the block a cell lies in; it goes up whenever a cell of the block changes.
    ///
    /// - Param x: column, in the grid.
    /// - Param y: row, in the grid.
    /// - Returns: the counter; 0 outside the grid.
    /// - Fails: never.
    u32 Generation(i32 x, i32 y) const;
    /// Returns how many times the grid was made again (`Create`, `CreateFromBytes`); paths and fields made before are
    /// out of date.
    ///
    /// - Fails: never.
    u32 Epoch() const { return epoch_; }
    /// Returns how many cells have an area.
    ///
    /// - Param area: below `kMaxAreas`.
    /// - Returns: the count; 0 for an area out of range.
    /// - Fails: never.
    u32 AreaCount(AreaId area) const { return area < kMaxAreas ? area_count_[area] : 0; }
    /// Returns whether every cell that has an area costs the same under a filter.
    ///
    /// - Fails: never.
    bool UniformCost(const Filter& filter) const;

    /// Returns the index of a cell, `y * width + x`.
    ///
    /// - Fails: never.
    u32 Index(i32 x, i32 y) const { return static_cast<u32>(y) * config_.width + static_cast<u32>(x); }
    /// Returns the cell a place on the plane lies in.
    ///
    /// - Param pos: a place; finite.
    /// - Param cell: receives the cell.
    /// - Returns: whether it lies in the grid.
    /// - Ownership: `cell` is written during the call.
    /// - Fails: never.
    bool CellAt(const Vec3& pos, GridCell* cell) const;
    /// Returns the middle of a cell on the plane.
    ///
    /// - Fails: never.
    Vec3 CenterOf(i32 x, i32 y) const;

    /// Returns the number of blocks of cells that have a generation counter.
    ///
    /// - Fails: never.
    u32 RegionCount() const { return static_cast<u32>(generation_.Size()); }
    /// Returns the index of the block a cell lies in; the cell must be in the grid.
    ///
    /// - Fails: never.
    u32 RegionIndex(i32 x, i32 y) const
    {
        return static_cast<u32>(y) / kGridRegionSize * regions_x_ + static_cast<u32>(x) / kGridRegionSize;
    }
    /// Returns the generation of a block by its index (0 for an index out of range).
    ///
    /// - Fails: never.
    u32 RegionGeneration(u32 region) const { return region < generation_.Size() ? generation_[region] : 0; }

private:
    GridConfig config_;
    Vector<AreaId> area_;
    Vector<u16> flags_;
    Vector<u32> generation_;
    u32 regions_x_ = 0;
    u32 epoch_ = 0;
    u32 area_count_[kMaxAreas] = {};
};

/// A path over cells, with the generations of the blocks it passes through.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: owns its vectors.
struct GridPath
{
    Vector<GridCell> cells;         ///< The cells from the start to the goal, each next to the one before.
    u32 epoch = 0;                  ///< The map's `Epoch` when the path was found.
    Vector<u32> region_index;       ///< The blocks the path touches, with those of the cells beside its diagonal steps.
    Vector<u32> region_generation;  ///< The generation of each at the time of the search.

    /// Returns whether no block the path depends on (the ones it passes through and the ones holding the cells beside
    /// its diagonal steps) has changed since it was found, and the map was not made again.
    ///
    /// - Param map: the map it was found on.
    /// - Returns: false when a cell of one of its blocks was set since.
    /// - Fails: never.
    bool IsCurrent(const GridMap& map) const;
};

namespace detail
{

/// An entry of the open list of a grid search.
struct GridHeapEntry
{
    f32 f;      ///< Cost so far plus the estimate (the key).
    f32 g;      ///< Cost so far (the greater one goes first among equal keys).
    u32 index;  ///< The cell index (the lower one goes first among equals).
};

/// Pushes onto a binary min-heap of entries.
void GridHeapPush(Vector<GridHeapEntry>* heap, const GridHeapEntry& e);
/// Pops the first entry of a non-empty heap.
GridHeapEntry GridHeapPop(Vector<GridHeapEntry>* heap);

}  // namespace detail

/// The settings of a `GridQuery`.
///
/// - Thread-safety: thread-compatible plain data.
struct GridQueryConfig
{
    u32 max_expansions = 1u << 22;  ///< The most cells one search expands before it gives up with `OutOfNodes`; a jump
                                    ///< point search also stops after 16 times as many cells scanned.
    bool jump_points = false;       ///< Use the jump point search when the grid allows it.
};

/// A* over a grid.
///
/// A step costs `cell_size` (times the square root of 2 when diagonal) times the cost of the area of the cell it
/// enters. Among equal estimates the node with the greater cost so far is expanded first, then the lower cell index, so
/// the path is the same on every run. The jump point search applies when `jump_points` is set, the grid has eight
/// neighbors and `GridCorners::Never`, and every area in use costs the same under the filter; it finds a path of the
/// same cost, looking at far fewer cells on open maps. Otherwise the plain search runs.
///
/// - Thread-safety: thread-compatible; one query is used by one thread at a time, many queries may read one map.
/// - Ownership: borrows the map for each call; keeps scratch memory for one search.
class GridQuery
{
public:
    /// Makes a query.
    ///
    /// - Param config: the settings.
    explicit GridQuery(const GridQueryConfig& config = GridQueryConfig()) : config_(config) {}

    /// Finds a cheapest path between two cells.
    ///
    /// - Param map: the grid.
    /// - Param start: the first cell; passable.
    /// - Param goal: the last cell; passable.
    /// - Param filter: a valid filter.
    /// - Param path: receives the path; cleared first.
    /// - Param cost: receives its cost in metres of ground; may be null.
    /// - Returns: `Ok`; `NotFound` when no route exists or an end is blocked; `OutOfNodes` at the budget;
    ///   `InvalidParam` for a cell outside the grid or an invalid filter.
    /// - Ownership: `path` is written during the call.
    /// - Fails: as the return says; `path` is empty then.
    Status FindPath(const GridMap& map, GridCell start, GridCell goal, const Filter& filter, GridPath* path, f32* cost);

    /// Returns whether the last search used the jump point search.
    ///
    /// - Fails: never.
    bool UsedJumpPoints() const { return used_jump_; }
    /// Returns the cells the last search expanded.
    ///
    /// - Fails: never.
    u32 Expansions() const { return expansions_; }

    /// Returns whether a straight line over the ground from one cell's middle to another's crosses only cells of one
    /// area that the filter passes (and a corner never cut when the rule says never).
    ///
    /// - Param map: the grid.
    /// - Param a: where the line starts.
    /// - Param b: where it ends.
    /// - Param filter: a valid filter.
    /// - Returns: false when a cell the line touches is blocked, excluded or of another area than `a`'s.
    /// - Fails: never.
    static bool LineOfSight(const GridMap& map, GridCell a, GridCell b, const Filter& filter);

    /// Makes a path of corner points from a cell path by line of sight: from each point the farthest cell it sees is
    /// the next point, so the path pulls tight round blocked cells.
    ///
    /// - Param map: the grid.
    /// - Param path: a cell path.
    /// - Param filter: a valid filter.
    /// - Param start_pos: where the agent starts, replacing the middle of the first cell when it lies in it.
    /// - Param end_pos: where it ends, likewise.
    /// - Param out: receives the points; cleared first.
    /// - Ownership: `out` is written during the call.
    /// - Fails: never; an empty path gives no points.
    static void Smooth(const GridMap& map, const GridPath& path, const Filter& filter, const Vec3& start_pos,
                       const Vec3& end_pos, Vector<Vec3>* out);

private:
    struct Node
    {
        f32 g = 0.0f;
        u32 parent = 0;
        u32 stamp = 0;
        bool closed = false;
    };
    bool Jump(const GridMap& map, const Filter& filter, i32 x, i32 y, i32 dx, i32 dy, GridCell goal, GridCell* out,
              u32* steps) const;
    Status Search(const GridMap& map, GridCell start, GridCell goal, const Filter& filter, bool jump, GridPath* path,
                  f32* cost);

    GridQueryConfig config_;
    Vector<Node> nodes_;
    Vector<detail::GridHeapEntry> heap_;
    f32 unit_cost_ = 1.0f;
    u32 stamp_ = 0;
    bool used_jump_ = false;
    u32 expansions_ = 0;
    mutable u32 work_ = 0;
};

/// A field of distances to one goal cell, for many agents heading to one place.
///
/// - Thread-safety: thread-compatible; reading is safe from many threads while nobody builds.
/// - Ownership: owns its distances.
class FlowField
{
public:
    /// Builds the field with a Dijkstra search from the goal over the cells a filter passes, with the costs and the
    /// corner rule `FindPath` uses.
    ///
    /// - Param map: the grid.
    /// - Param goal: a passable cell.
    /// - Param filter: a valid filter.
    /// - Returns: `Ok`, `NotFound` for a blocked goal or `InvalidParam` for a cell outside the grid or an invalid
    /// filter.
    /// - Ownership: nothing of the map is kept but its shape and generations; the field is current while they match.
    /// - Fails: as the return says; the field is empty then.
    Status Build(const GridMap& map, GridCell goal, const Filter& filter);

    /// Returns the cost from a cell to the goal.
    ///
    /// - Param cell: any cell.
    /// - Returns: the cost, or a negative number for a cell that is outside the grid or cannot reach the goal.
    /// - Fails: never.
    f32 Distance(GridCell cell) const;
    /// Returns the cell to step to from a cell: the neighbor the search came from, the cheapest way on.
    ///
    /// - Param cell: any cell.
    /// - Param next: receives the neighbor.
    /// - Returns: false at the goal and at cells that cannot reach it.
    /// - Ownership: `next` is written during the call.
    /// - Fails: never.
    bool Next(GridCell cell, GridCell* next) const;
    /// Returns the unit direction on the ground plane toward `Next` (zero where there is none).
    ///
    /// - Fails: never.
    Vec3 SampleFlow(GridCell cell) const;
    /// Returns whether the map's cells in the field's reach are as they were when it was built.
    ///
    /// - Param map: the map it was built from.
    /// - Fails: never.
    bool IsCurrent(const GridMap& map) const;

private:
    GridConfig config_;
    Vector<f32> dist_;
    u32 epoch_ = 0;
    Vector<u32> next_;
    Vector<u32> generations_;
    GridCell goal_;
};

}  // namespace vse::nav
