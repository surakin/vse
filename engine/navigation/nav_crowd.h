#pragma once

//! Many agents at once: each has a goal, a path from the path service, a follower and avoidance parameters, and one
//! `Update` steps them all in a fixed pipeline (paths, preferred velocities, avoidance, movement) over fixed chunks, so
//! the state after any number of steps is the same at any thread count.

#include "containers/span.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/parallel_for.h"
#include "jobs/scheduler.h"
#include "math/vector.h"
#include "navigation/nav_avoid.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "navigation/path_follow.h"
#include "navigation/path_service.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The most agents a crowd can be set to hold.
inline constexpr u32 kMaxCrowdAgents = 65536;

/// What a crowd does.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct CrowdConfig
{
    u32 max_agents = 1024;   ///< The most agents alive at once, 1 to `kMaxCrowdAgents` (the setting `nav.max_agents`).
    u32 path_budget = 2000;  ///< The node expansions all path requests share in one update (`nav.query_budget_nodes`).
    PathServiceConfig path;  ///< The path service the crowd runs.
    u32 query_nodes = 1024;  ///< The node pool of the queries the stages use, 64 to `kMaxPoolNodes`.
    u32 chunk = 16;          ///< Agents per job in the parallel stages, at least 1.
    u32 wall_interval = 8;   ///< An agent fetches the walls near it every this many updates (staggered by id); 0 never.
    u32 replans_per_update = 16;  ///< The most agents whose route went stale that search again in one update, oldest
                                  ///< first; 0 is no limit.
    bool distance_lod = false;    ///< Agents farther than `lod_range` from the focus move every `lod_period` updates.
    f32 lod_range = 40.0f;        ///< Metres from the focus within which an agent moves on every update.
    u32 lod_period = 4;  ///< The updates between the steps of a far agent, 1 to 16; its step is that many times longer.
};

/// Checks a configuration.
///
/// - Param config: the values to check.
/// - Returns: `Ok`, or `InvalidParam` for a number outside its range, or a range that is not finite.
/// - Fails: `InvalidParam` as above.
Status Validate(const CrowdConfig& config);

/// What one agent is like.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct CrowdAgentParams
{
    FollowerConfig follower;   ///< How it walks a path (its `arrive_radius` is the follower's own).
    AvoidanceParams avoid;     ///< How it keeps clear of others.
    Filter filter;             ///< The areas it may use and its agent type (the mesh of that size is the one it walks).
    f32 settle_radius = 0.6f;  ///< Within this distance of its goal an agent that no longer makes headway has arrived.
    f32 settle_time = 0.5f;    ///< Seconds of standing nearly still, within `settle_radius`, that count as arrived.
};

/// Checks an agent's parameters.
///
/// - Param params: the values to check.
/// - Returns: `Ok`, or `InvalidParam` when the follower configuration, the avoidance parameters or the filter are
///   invalid, the follower plays crossings itself (`manual_traverse`: a crowd never completes them), or the settling
///   radius is below 0 or its time is not over 0.
/// - Fails: `InvalidParam` as above.
Status Validate(const CrowdAgentParams& params);

/// What an agent is doing.
enum class CrowdState : u8
{
    Idle,     ///< No goal.
    Waiting,  ///< Has a goal and waits for its path.
    Moving,   ///< Walking its path (also while it crosses an off-mesh link).
    Arrived,  ///< At its goal, or within the settling radius and standing.
    Blocked,  ///< Stopped short: no route reaches the goal (or no polygon is near it), or no headway after one new
              ///< search.
    Failed,   ///< The path could not be kept (the mesh changed under it, a search failed, or a path was refused 6
              ///< times).
};

/// An agent as the host sees it.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct CrowdAgentView
{
    CrowdState state = CrowdState::Idle;             ///< What it is doing.
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);          ///< Where it is.
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);          ///< How it moved in the last update.
    Vec3 goal = Vec3(0.0f, 0.0f, 0.0f);              ///< The goal it was given, snapped onto the mesh (zero with none).
    Vec3 desired_velocity = Vec3(0.0f, 0.0f, 0.0f);  ///< The velocity avoidance chose in the last update, before the
                                                     ///< agent's own acceleration limit.
};

/// A crowd of agents on one mesh.
///
/// Every `Update` runs, in this order and over agents in the order of their ids: path requests are queued and the path
/// service runs within the frame's budget; finished paths are handed to their agents; every agent works out how it
/// wants to move (one job per chunk of agents, each reading only its own state); the avoidance world solves all
/// velocities from the states as they were; every agent moves by its solved velocity (one job per chunk again). The
/// outcome depends on the inputs, never on the number of threads or their timing.
///
/// - Thread-safety: owner-thread-only: every call, `Update` included, is made by the thread that owns the scheduler,
///   outside any job; the mesh must not change during `Update`.
/// - Ownership: borrows the mesh and the scheduler (both outlive the crowd); owns its agents, queries and path service.
class Crowd
{
public:
    /// Makes an empty crowd.
    ///
    /// - Param mesh: the navigation mesh the agents walk.
    /// - Param scheduler: runs the parallel stages and the path service; null runs them on the calling thread, with the
    /// same results.
    /// - Param config: the sizes; values outside their ranges are clamped.
    /// - Ownership: borrows the mesh and the scheduler.
    /// - Fails: never.
    Crowd(const NavMesh* mesh, jobs::Scheduler* scheduler, const CrowdConfig& config);
    Crowd(const Crowd&) = delete;
    Crowd& operator=(const Crowd&) = delete;

    /// Adds an agent standing on the mesh near a place.
    ///
    /// - Param params: valid parameters; copied.
    /// - Param pos: where it stands; snapped onto a polygon within the follower's `snap_extents`.
    /// - Param id: receives its id (from 1; the lowest id of a removed agent is used again, so an id is valid until its
    /// agent is removed); not null.
    /// - Returns: `Ok`; `InvalidParam`; `NotFound` when no polygon the filter passes is near; `Budget` when
    ///   `max_agents` agents are alive or the ids ran out (`kMaxAvoidAgents` agents were added over the crowd's life).
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says; `id` is 0 then.
    Status AddAgent(const CrowdAgentParams& params, const Vec3& pos, u32* id);

    /// Removes an agent, dropping its path request.
    ///
    /// - Param id: an agent of this crowd.
    /// - Returns: `Ok`, or `NotFound` for an id that is not held.
    /// - Fails: as the return says.
    Status RemoveAgent(u32 id);

    /// Gives an agent a goal: it asks for a path in the next update and walks it.
    ///
    /// - Param id: an agent of this crowd.
    /// - Param goal: a finite place; snapped onto a polygon within the follower's `snap_extents`.
    /// - Returns: `Ok`; `InvalidParam`; `NotFound` for an id that is not held or a goal with no polygon near it.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says; the agent keeps what it was doing.
    Status SetGoal(u32 id, const Vec3& goal);

    /// Gives several agents goals around one place, so that they do not crowd the same point: the agent nearest the
    /// place takes the place itself and the others rings of a hexagonal pattern around it, nearest first (ties by id).
    ///
    /// - Param ids: agents of this crowd, each once.
    /// - Param center: the place; finite.
    /// - Param spacing: metres between neighbouring goals, over 0 (twice the avoidance radius is a fit).
    /// - Returns: `Ok`; `InvalidParam`; `NotFound` for an id that is not held or a centre with no polygon near it for
    ///   some agent (nothing changes in these cases). Meant for groups of up to a few hundred: the cost grows with the
    ///   square of the group. A goal of the pattern that has no polygon near it falls back to the centre.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says.
    Status SetGroupGoal(Span<const u32> ids, const Vec3& center, f32 spacing);

    /// Takes the goal from an agent: it stops and has no goal.
    ///
    /// - Param id: an agent of this crowd.
    /// - Returns: `Ok`, or `NotFound`.
    /// - Fails: as the return says.
    Status ClearGoal(u32 id);

    /// Controls an agent directly: it walks at a velocity (limited to its maximum speed) instead of toward a goal,
    /// still avoiding others and sliding along walls, until it is given a goal or the velocity of zero.
    ///
    /// - Param id: an agent of this crowd.
    /// - Param velocity: finite, on the ground plane (y is ignored).
    /// - Returns: `Ok`; `InvalidParam`; `NotFound`.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says.
    Status SetVelocityTarget(u32 id, const Vec3& velocity);

    /// Sets the place that agents are near when `distance_lod` is on (the camera, say).
    ///
    /// - Param focus: finite; a value that is not finite is ignored.
    /// - Fails: never.
    void SetFocus(const Vec3& focus);

    /// Steps the crowd.
    ///
    /// - Param dt: seconds, over 0 and at most 0.25 divided by `lod_period` with `distance_lod`; use the same step
    ///   every time.
    /// - Returns: `Ok`, or `InvalidParam` for a bad step (nothing changes).
    /// - Ownership: nothing is kept.
    /// - Aborts: called from inside a job or from a thread that does not own the scheduler.
    /// - Fails: as the return says.
    Status Update(f32 dt);

    /// Reads an agent.
    ///
    /// - Param id: an agent of this crowd.
    /// - Param out: receives the view; not null.
    /// - Returns: `Ok`, or `NotFound` (`out` is unchanged).
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status Get(u32 id, CrowdAgentView* out) const;

    /// Returns the agents alive.
    ///
    /// - Fails: never.
    u32 Count() const { return live_; }

    /// Returns the updates made.
    ///
    /// - Fails: never.
    u64 Tick() const { return tick_; }

    /// Returns a hash of the agents' states (ids, positions, velocities, states and goals, in id order), to compare
    /// runs and thread counts.
    ///
    /// - Fails: never.
    u64 StateHash() const;

    /// Returns how many agents stood still in the last update because their route had gone stale (a tile was rebuilt
    /// under it) and `replans_per_update` agents were served before them.
    ///
    /// - Fails: never.
    u32 HeldBack() const { return held_; }

    /// Returns the path service's node expansions in the last update.
    ///
    /// - Fails: never.
    u32 LastPathExpansions() const { return service_.LastFrameExpansions(); }

private:
    struct Agent
    {
        explicit Agent(const FollowerConfig& config) : follower(config) {}
        bool alive = false;
        u32 avoid_id = 0;
        CrowdAgentParams params;
        PathFollower follower;
        CrowdState state = CrowdState::Idle;
        bool direct = false;
        bool has_goal = false;
        u32 adopt_failures = 0;
        u64 stale_since = 0;   // the update its route was first seen stale in; 0 when it is not
        bool hold = false;     // stands this update, waiting its turn to search again
        bool partial = false;  // the route found does not reach the goal
        Vec3 direct_vel = Vec3(0.0f, 0.0f, 0.0f);
        bool walls_known = false;
        bool stepping = false;  // takes part in this update's movement stages
        Vec3 goal = Vec3(0.0f, 0.0f, 0.0f);
        PolyRef goal_poly;
        QueryTicket ticket;
        Vec3 pos = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 vel = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 wanted = Vec3(0.0f, 0.0f, 0.0f);  // the preferred velocity of this update
        Vec3 solved = Vec3(0.0f, 0.0f, 0.0f);  // the velocity avoidance gave
        f32 slow = 0.0f;
        f32 elapsed = 0.0f;  // time since the agent last moved (distance lod)
        f32 step_dt = 0.0f;  // the step it takes in this update
    };

    struct StageJob;
    static void PrepareRange(void* user, usize begin, usize end);
    static void AdvanceRange(void* user, usize begin, usize end);
    void PrepareOne(Agent* a, NavMeshQuery& query);
    void AdvanceOne(Agent* a, NavMeshQuery& query);
    void RunStage(Vector<u32>& active, jobs::ParallelForFn fn);
    void CollectPaths();
    void FinishStep();
    Agent* Find(u32 id);
    const Agent* Find(u32 id) const;

    const NavMesh* mesh_;
    jobs::Scheduler* scheduler_;
    CrowdConfig config_;
    PathService service_;
    AvoidanceWorld avoid_;
    NavMeshQuery main_query_;
    Vector<UniquePtr<NavMeshQuery>> queries_;
    Vector<UniquePtr<Agent>> agents_;
    u32 live_ = 0;
    u64 tick_ = 0;
    u32 held_ = 0;
    Vec3 focus_ = Vec3(0.0f, 0.0f, 0.0f);
};

}  // namespace vse::nav
