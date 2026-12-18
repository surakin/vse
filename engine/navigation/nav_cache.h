#pragma once

//! A mesh that follows a changing world: obstacles that cut the walkable surface, and rebuilds of the tiles that a
//! change touches. The eroded surface of each tile is kept after its first rebuild, so a new obstacle repaints and
//! rebuilds only the stages after the erosion, a few tiles a frame, and the finished tiles are swapped into the mesh at
//! one point in the frame, each with a new salt (every reference into it goes stale).

#include "containers/span.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "math/geometry.h"
#include "math/vector.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_compact.h"
#include "navigation/nav_geometry.h"
#include "navigation/nav_mesh.h"
#include "navigation/status.h"
#include "navigation/tile_grid.h"
#include "types.h"

namespace vse::nav
{

/// The most obstacles a cache can be set to hold.
inline constexpr u32 kMaxObstacles = 65536;

/// What a tile cache does.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct TileCacheConfig
{
    u32 rebuilds_per_frame = 2;  ///< The most tiles one `Update` rebuilds, 1 to 256 (the setting
                                 ///< `nav.tile_rebuilds_per_frame`).
    u32 max_obstacles = 4096;    ///< The most obstacles held at once, 1 to `kMaxObstacles`.
    u32 agent = 0;               ///< The index of the agent type in the mesh (0 when it is out of range).
    BakeOptions options;         ///< The options the mesh was baked with.
};

/// Keeps one agent type's tiles of a mesh up to date with obstacles and changed geometry.
///
/// An obstacle is a shape that makes the surface inside it not walkable. It is grown by the agent's radius, because
/// the surface was already moved in from walls by that radius when the obstacle appeared. `AddCylinder`, `AddBox` and
/// `AddOrientedBox` queue the tiles the obstacle touches; `Update` rebuilds the oldest queued ones, at most
/// `rebuilds_per_frame` per call, on the scheduler, and swaps the results into the mesh in queue order, so the mesh
/// after any number of updates is the same at any thread count and equals a fresh bake with the same obstacles.
///
/// - Thread-safety: owner-thread-only: every call, `Update` included, is made by the thread that owns the scheduler,
///   outside any job, and nothing else uses the mesh during `Update` (the swap changes its tiles).
/// - Ownership: borrows the mesh, the grid, the triangle set, the bins and the scheduler, all of which outlive the
///   cache; copies the base volumes; owns the obstacles and the kept layers.
class TileCache
{
public:
    /// Makes a cache over a mesh that was baked from the given geometry. Nothing is rebuilt until something changes.
    ///
    /// - Param mesh: the mesh to keep up to date; its grid is `grid`.
    /// - Param grid: the tile grid of the mesh.
    /// - Param triangles: the geometry the mesh was baked from; the host may change it and call `RebuildRegion`.
    /// - Param bins: the bins of `triangles` in `grid`; the host remakes them when it changes the geometry.
    /// - Param agent: the agent type the mesh was baked for (`config.agent` indexes the mesh's types).
    /// - Param volumes: the area volumes of the bake, copied.
    /// - Param config: the sizes; values outside their ranges are clamped.
    /// - Param scheduler: runs the rebuilds; null runs them on the calling thread, with the same results.
    /// - Ownership: borrows everything but the volumes.
    /// - Fails: never.
    TileCache(NavMesh* mesh, const TileGrid* grid, const TriangleSet* triangles, const TileBins* bins,
              const AgentType& agent, Span<const AreaVolume> volumes, const TileCacheConfig& config,
              jobs::Scheduler* scheduler);
    TileCache(const TileCache&) = delete;
    TileCache& operator=(const TileCache&) = delete;

    /// Adds an upright cylinder obstacle.
    ///
    /// - Param centre: the middle of the base on the ground plane (its Y is ignored).
    /// - Param radius: above zero.
    /// - Param min_y: the bottom, in metres.
    /// - Param max_y: the top; above `min_y`.
    /// - Param id: receives the obstacle's id (from 1; ids are not reused); not null.
    /// - Returns: `Ok`; `InvalidParam` for a number that is not finite or out of range; `Budget` at `max_obstacles`.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says; `id` is 0 then.
    Status AddCylinder(const Vec3& centre, f32 radius, f32 min_y, f32 max_y, u32* id);

    /// Adds an axis-aligned box obstacle.
    ///
    /// - Param box: in world space; finite and not empty.
    /// - Param id: receives the obstacle's id; not null.
    /// - Returns: as `AddCylinder`.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as `AddCylinder`.
    Status AddBox(const Aabb& box, u32* id);

    /// Adds a box obstacle turned about the vertical axis.
    ///
    /// - Param centre: the middle of the box.
    /// - Param half_extents: half its size along its own axes: x along `forward`, y up, z across; all above zero.
    /// - Param forward: where its x axis points on the ground plane (y is ignored); not zero. Normalized inside, with
    ///   `Sqrt`, so no angle is needed.
    /// - Param id: receives the obstacle's id; not null.
    /// - Returns: as `AddCylinder`.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as `AddCylinder`.
    Status AddOrientedBox(const Vec3& centre, const Vec3& half_extents, const Vec3& forward, u32* id);

    /// Removes an obstacle and queues the tiles it touched.
    ///
    /// - Param id: an obstacle of this cache.
    /// - Returns: `Ok`, or `NotFound` for an id that is not held.
    /// - Fails: as the return says.
    Status RemoveObstacle(u32 id);

    /// Rebuilds the tiles a region touches from the geometry again, dropping what was kept for them: a door mesh
    /// removed, a level piece moved. The host has changed the triangle set and remade its bins first.
    ///
    /// - Param bound: the changed region; finite and not empty.
    /// - Returns: `Ok`, or `InvalidParam` for a box that is empty or not finite.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says.
    Status RebuildRegion(const Aabb& bound);

    /// Rebuilds the oldest queued tiles and swaps them into the mesh.
    ///
    /// - Returns: the number of tiles swapped in.
    /// - Ownership: nothing is kept.
    /// - Aborts: when tiles are queued, called from inside a job or from a thread that does not own the scheduler.
    /// - Fails: a tile whose bake fails keeps its old version in the mesh and is counted by `FailedRebuilds`.
    u32 Update();

    /// Returns the tiles waiting for a rebuild.
    ///
    /// - Fails: never.
    u32 Pending() const { return static_cast<u32>(queue_.Size()); }

    /// Returns the obstacles held.
    ///
    /// - Fails: never.
    u32 ObstacleCount() const { return static_cast<u32>(obstacles_.Size()); }

    /// Returns how many rebuilds failed over the cache's life.
    ///
    /// - Fails: never.
    u32 FailedRebuilds() const { return failed_; }

    /// Returns the tiles that have a kept layer.
    ///
    /// - Fails: never.
    u32 KeptLayers() const;

private:
    struct Obstacle
    {
        u32 id = 0;
        AreaVolume volume;
        Aabb bounds;
    };
    struct Layer
    {
        bool valid = false;
        CompactHeightField field;
    };
    struct RebuildJob;
    static void RebuildRange(void* user, usize begin, usize end);
    Status Insert(const AreaVolume& volume, const Aabb& bounds, u32* id);
    void Queue(const Aabb& bounds, bool drop_layers);
    Status Rebuild(u32 tile_index, TileMesh* out);

    NavMesh* mesh_;
    const TileGrid* grid_;
    const TriangleSet* triangles_;
    const TileBins* bins_;
    AgentType agent_;
    Vector<AreaVolume> base_;
    TileCacheConfig config_;
    jobs::Scheduler* scheduler_;
    Vector<Obstacle> obstacles_;  // ascending by id
    Vector<Layer> layers_;
    Vector<u32> queue_;
    Vector<u8> queued_;
    u32 next_id_ = 1;
    u32 failed_ = 0;
};

}  // namespace vse::nav
