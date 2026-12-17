#pragma once

//! Local avoidance: agents that do not walk through each other or into walls. Each agent picks, among the velocities
//! close to the one it wants, the nearest that every neighbour's and every wall's half-plane allows (optimal reciprocal
//! collision avoidance, ORCA, on the ground plane). Written with `+ - * /` and `Sqrt` only, no hashing and no order
//! that depends on the thread count: the same inputs give the same velocities on every machine and at any thread count.

#include "containers/span.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "math/vector.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "navigation/status.h"
#include "spatial/dynamic_bvh.h"
#include "types.h"

namespace vse::nav
{

/// The most neighbours an agent considers.
inline constexpr u32 kMaxAvoidNeighbors = 64;

/// The most agents an `AvoidanceWorld` holds.
inline constexpr u32 kMaxAvoidAgents = 1u << 20;

/// How an agent avoids. Ranges are checked by `Validate`; `AvoidanceWorld` refuses a value outside them.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct AvoidanceParams
{
    f32 radius = 0.3f;         ///< Body radius in metres, 0.05 to 5.
    f32 max_speed = 3.5f;      ///< The fastest it may move in metres per second, over 0 up to 100.
    f32 neighbor_dist = 5.0f;  ///< It sees agents whose centres are this near (plus their radius), over 0 up to 100.
    u32 max_neighbors = 10;    ///< It considers this many nearest agents, 1 to `kMaxAvoidNeighbors`.
    f32 time_horizon = 2.0f;   ///< Seconds ahead it avoids other agents, 0.1 to 30.
    f32 wall_horizon = 0.25f;  ///< Seconds ahead it avoids walls, 0.1 to 30: an agent slows toward a border as its
                               ///< distance over this, so a long horizon makes it creep up to a path corner that lies
                               ///< on the border.
    f32 separation_weight = 0.0f;  ///< 0 to 1: how much of the maximum speed pushes it away from agents closer than
                                   ///< touching plus a margin.
};

/// Checks avoidance parameters.
///
/// - Param params: the values to check.
/// - Returns: `Ok`, or `InvalidParam` for a value that is not finite or outside the ranges given on the fields.
/// - Fails: `InvalidParam` as above.
Status Validate(const AvoidanceParams& params);

/// What an agent sees of another.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct AvoidNeighbor
{
    u32 id = 0;         ///< Breaks ties of distance.
    Vec3 pos;           ///< Where it is.
    Vec3 vel;           ///< How it moves now.
    f32 radius = 0.3f;  ///< Its body radius.
};

/// Chooses a velocity for an agent: the one nearest its preferred velocity, no faster than its maximum speed, that the
/// nearest `max_neighbors` neighbours (sorted by distance, then id) and the walls allow. When the constraints cannot
/// all hold, the walls come first and the rest are met as far as they can be. The y components are ignored (the result
/// has y 0).
///
/// - Param pos: where the agent is.
/// - Param vel: how it moves now.
/// - Param preferred: the velocity it would like.
/// - Param params: valid parameters.
/// - Param neighbors: the agents it may avoid; any order (they are sorted here), none of them itself.
/// - Param walls: border segments near it.
/// - Param dt: the step in seconds, over 0 up to 1; the time within which a present overlap is undone.
/// - Param out: receives the velocity; not null.
/// - Returns: `Ok`, or `InvalidParam` for a position or velocity that is not finite, bad parameters, a bad step or too
///   many neighbours.
/// - Ownership: nothing is kept.
/// - Fails: as the return says; `out` is zero then.
Status ComputeAvoidance(const Vec3& pos, const Vec3& vel, const Vec3& preferred, const AvoidanceParams& params,
                        Span<const AvoidNeighbor> neighbors, Span<const WallSegment> walls, f32 dt, Vec3* out);

/// A set of agents that avoid each other, found through the spatial module's dynamic tree.
///
/// - Thread-safety: thread-compatible; `Solve` runs agents on the scheduler it is given and reads the others' states as
///   they were when it started; with a scheduler, `Solve` is owner-thread-only (not from inside a job).
/// - Ownership: owns the agents and the tree; borrows the scheduler (it must outlive the world).
class AvoidanceWorld
{
public:
    /// Makes an empty world.
    ///
    /// - Param scheduler: runs `Solve` in parallel; null solves on the calling thread.
    /// - Ownership: borrows the scheduler.
    explicit AvoidanceWorld(jobs::Scheduler* scheduler = nullptr);
    AvoidanceWorld(const AvoidanceWorld&) = delete;
    AvoidanceWorld& operator=(const AvoidanceWorld&) = delete;

    /// Adds an agent at rest.
    ///
    /// - Param params: valid parameters.
    /// - Param pos: where it is.
    /// - Param id: receives its id (from 1; ids are not reused); not null.
    /// - Returns: `Ok`; `InvalidParam`; `Budget` once `kMaxAvoidAgents` agents have been added over the world's life
    ///   (removed ones count).
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says.
    Status Add(const AvoidanceParams& params, const Vec3& pos, u32* id);

    /// Removes an agent.
    ///
    /// - Param id: an agent's id.
    /// - Returns: `Ok`, or `NotFound`.
    /// - Fails: as the return says.
    Status Remove(u32 id);

    /// Sets where an agent is, how it moves and what it wants; call it once a tick before `Solve`.
    ///
    /// - Param id: an agent's id.
    /// - Param pos: its place.
    /// - Param vel: its velocity.
    /// - Param preferred: the velocity it would like.
    /// - Returns: `Ok`, `NotFound`, or `InvalidParam` for a value that is not finite.
    /// - Fails: as the return says.
    Status SetState(u32 id, const Vec3& pos, const Vec3& vel, const Vec3& preferred);

    /// Replaces an agent's parameters.
    ///
    /// - Param id: an agent's id.
    /// - Param params: valid parameters.
    /// - Returns: `Ok`, `NotFound` or `InvalidParam`.
    /// - Fails: as the return says.
    Status SetParams(u32 id, const AvoidanceParams& params);

    /// Fetches the border segments around an agent from the mesh and keeps them for `Solve`: those within the distance
    /// it can travel in its wall horizon plus its radius, plus a margin of a metre.
    ///
    /// - Param id: an agent's id.
    /// - Param query: a query over the mesh.
    /// - Param filter: the agent's filter.
    /// - Returns: `Ok`; `OutOfNodes` when the search around the agent was cut short (the segments found are kept);
    ///   `NotFound` for an id that is not held or an agent that is not over the mesh; `Stale`; `InvalidParam`.
    /// - Ownership: the segments are copied.
    /// - Fails: as the return says; on a failure the old segments stay.
    Status RefreshWalls(u32 id, NavMeshQuery& query, const Filter& filter);

    /// Chooses every agent's new velocity from the states set so far.
    ///
    /// - Param dt: the step in seconds, over 0 up to 1.
    /// - Returns: `Ok`, or `InvalidParam` for a bad step (nothing changes).
    /// - Ownership: nothing is kept.
    /// - Aborts: a scheduler was given and this is called from inside a job or from a thread that does not own the
    ///   scheduler.
    /// - Fails: as the return says.
    Status Solve(f32 dt);

    /// Returns the velocity `Solve` chose for an agent.
    ///
    /// - Param id: an agent's id.
    /// - Returns: the velocity (zero for an id that is not held, or before the first `Solve`).
    /// - Fails: never.
    Vec3 Velocity(u32 id) const;

    /// Returns the number of agents.
    ///
    /// - Fails: never.
    u32 Count() const { return live_; }

private:
    struct Agent
    {
        bool alive = false;
        AvoidanceParams params;
        Vec3 pos = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 vel = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 preferred = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 result = Vec3(0.0f, 0.0f, 0.0f);
        spatial::ProxyId proxy = spatial::kInvalidProxy;
        Vector<WallSegment> walls;
    };

    struct SolveJob;
    static void SolveRange(void* user, usize begin, usize end);
    void SolveOne(u32 index, f32 dt);

    jobs::Scheduler* scheduler_;
    Vector<Agent> agents_;
    spatial::DynamicBvh tree_;
    u32 live_ = 0;
    f32 widest_ = 0.0f;
};

}  // namespace vse::nav
