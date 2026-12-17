#pragma once

//! Walking a path: the polygon corridor an agent holds while it moves, and a follower that steers along it with a
//! look-ahead, an arrival profile, a limited acceleration and turn rate, off-mesh traversals and replan rules. Both use
//! `+ - * / Sqrt` only (no trigonometry), so the same steps give the same positions on every machine.

#include "containers/span.h"
#include "containers/vector.h"
#include "math/vector.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "navigation/refs.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The most polygons a corridor holds by default.
inline constexpr u32 kDefaultCorridorPolys = 256;

/// The polygons an agent will walk through, from the one it stands in (the first) to the one that holds its target
/// (the last), kept up to date as it moves.
///
/// - Thread-safety: thread-compatible; it never keeps a pointer into a mesh or a query, so every call takes the query.
/// - Ownership: owns its polygon list and the position and target.
class PathCorridor
{
public:
    /// Makes an empty corridor.
    ///
    /// - Param max_polys: the most polygons it holds, at least 2; a longer path is cut at the end.
    /// - Fails: never.
    explicit PathCorridor(u32 max_polys = kDefaultCorridorPolys);

    /// Puts the agent in a polygon at a place and empties the path (the corridor is that polygon alone).
    ///
    /// - Param poly: a valid reference.
    /// - Param pos: finite; taken as is.
    /// - Returns: `Ok`, or `InvalidParam` for a position that is not finite or a reference that is null.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says.
    Status Reset(PolyRef poly, const Vec3& pos);

    /// Sets the path to a target.
    ///
    /// - Param target: where the path ends; finite.
    /// - Param path: polygons from the current one to the last, as `FindPath` gives them; the first must be the current
    ///   polygon.
    /// - Returns: `Ok`; `InvalidParam` for an empty path, one that does not start at the current polygon or a target
    ///   that is not finite.
    /// - Ownership: the path is copied.
    /// - Fails: as the return says.
    Status SetPath(const Vec3& target, Span<const PolyRef> path);

    /// Moves the agent toward a position along the surface, sliding along walls, and trims the corridor so its first
    /// polygon is the one the agent is in now. One surface walk: its cost is that of `MoveAlongSurface`.
    ///
    /// - Param query: a query over the mesh the corridor's polygons belong to.
    /// - Param to: the wanted position.
    /// - Param filter: the filter of the agent.
    /// - Returns: `Ok`; `Stale` when the current polygon is no longer valid; `InvalidParam`; `OutOfNodes` (the
    ///   position still moved as far as found).
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says; on `Stale` nothing changes.
    Status MovePosition(NavMeshQuery& query, const Vec3& to, const Filter& filter);

    /// Moves the end of the path: the new target is clamped onto the last polygon.
    ///
    /// - Param query: a query over the mesh.
    /// - Param target: the wanted target; finite.
    /// - Returns: `Ok`, `Stale` or `InvalidParam`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status MoveTarget(NavMeshQuery& query, const Vec3& target);

    /// Puts the agent somewhere else in the corridor (after an off-mesh crossing): the polygons before `poly` are
    /// dropped.
    ///
    /// - Param poly: a polygon of the corridor.
    /// - Param pos: where the agent is now; finite.
    /// - Returns: `Ok`, or `InvalidParam` when `poly` is not in the corridor.
    /// - Ownership: nothing is kept but the values.
    /// - Fails: as the return says.
    Status Relocate(PolyRef poly, const Vec3& pos);

    /// Shortens the corridor with a ray from the agent toward a point: when the ray passes through polygons that the
    /// corridor goes around, the corridor takes the direct way. One raycast per call.
    ///
    /// - Param query: a query over the mesh.
    /// - Param next: the point to look at (usually the next corner).
    /// - Param range: how far to look, in metres, over 0.
    /// - Param filter: the filter of the agent.
    /// - Returns: `Ok` (also when nothing was shortened), `Stale` or `InvalidParam`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status OptimizePathVisibility(NavMeshQuery& query, const Vec3& next, f32 range, const Filter& filter);

    /// Looks for a cheaper route to the end with a short search: at most `expansions` polygon expansions. The search
    /// replaces the corridor only when it reaches the end. One bounded search per call.
    ///
    /// - Param query: a query over the mesh; its budget is restored.
    /// - Param filter: the filter of the agent.
    /// - Param expansions: at least 1.
    /// - Returns: `Ok` (also when nothing better was found), `Stale` or `InvalidParam`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status OptimizePathTopology(NavMeshQuery& query, const Filter& filter, u32 expansions);

    /// Checks the first polygons of the corridor.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param ahead: how many polygons from the first to check, at least 1.
    /// - Returns: as `NavMeshQuery::IsPathValid`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status IsValid(const NavMeshQuery& query, const Filter& filter, u32 ahead) const;

    /// Pulls the corridor tight into its next corners.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent (it chooses among off-mesh links).
    /// - Param max_corners: at least 1; the list is cut there.
    /// - Param out: receives the corners as `FindStraightPath` gives them; replaced.
    /// - Returns: as `FindStraightPath`.
    /// - Ownership: `out` is written during the call; nothing is kept.
    /// - Fails: as the return says; `out` is empty then.
    Status FindCorners(const NavMeshQuery& query, const Filter& filter, u32 max_corners,
                       Vector<StraightPoint>* out) const;

    /// Returns where the agent is.
    ///
    /// - Fails: never.
    const Vec3& Position() const { return pos_; }
    /// Returns where the path ends.
    ///
    /// - Fails: never.
    const Vec3& Target() const { return target_; }
    /// Returns the polygons, the first being the agent's.
    ///
    /// - Fails: never.
    Span<const PolyRef> Path() const { return Span<const PolyRef>(path_.Data(), path_.Size()); }
    /// Returns the polygon the agent is in (null for an empty corridor).
    ///
    /// - Fails: never.
    PolyRef FirstPoly() const { return path_.Size() > 0 ? path_[0] : PolyRef(); }
    /// Returns the polygon that holds the target (null for an empty corridor).
    ///
    /// - Fails: never.
    PolyRef LastPoly() const { return path_.Size() > 0 ? path_[path_.Size() - 1] : PolyRef(); }
    /// Returns whether polygons were cut off the end because the path was longer than the corridor holds: the last
    /// polygon is then not the one that holds the target. The follower searches again when it gets there.
    ///
    /// - Fails: never.
    bool Truncated() const { return truncated_; }

private:
    void Truncate();

    bool truncated_ = false;

    u32 max_polys_;
    Vector<PolyRef> path_;
    Vector<PolyRef> scratch_;
    Vector<PolyRef> scratch2_;
    Vec3 pos_;
    Vec3 target_;
};

/// How the follower answers a changed world; combine with `|`.
inline constexpr u32
    kReplanTargetMoved = 1;  ///< `MoveTarget` farther than `replan_distance` from the target searches again.
inline constexpr u32
    kReplanInvalid = 2;  ///< A corridor that is no longer valid (a closed door, a removed tile) searches again.
inline constexpr u32
    kReplanBlocked = 4;  ///< An agent that stops making headway searches again once before it reports `Blocked`.

/// What a follower does.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct FollowerConfig
{
    f32 max_speed = 3.5f;   ///< Metres per second.
    f32 max_accel = 8.0f;   ///< Metres per second squared, for speeding up and for braking.
    f32 turn_rate = 6.0f;   ///< How fast the heading may turn, in radians per second (a chord limit, no trigonometry).
    f32 look_ahead = 1.5f;  ///< Within this distance of a corner the aim bends toward the corner after it.
    f32 arrive_radius = 0.1f;    ///< Metres from the end at which the agent has arrived.
    f32 replan_distance = 1.0f;  ///< See `kReplanTargetMoved`.
    f32 stuck_time = 1.0f;       ///< Seconds of little headway that count as blocked.
    f32 stuck_ratio = 0.2f;      ///< Headway below this share of the wanted step is little.
    f32 traverse_speed = 3.0f;   ///< Metres per second along an off-mesh link when the follower moves the agent itself.
    f32 optimize_range = 5.0f;   ///< Metres a visibility check looks ahead; 0 turns it off.
    u32 topology_interval = 0;  ///< Every this many updates a bounded search tries to shorten the corridor; 0 is never.
    u32 topology_budget = 32;   ///< Expansions of that search.
    u32 replan_flags = kReplanTargetMoved | kReplanInvalid | kReplanBlocked;  ///< The `kReplan...` rules in force.
    u32 corridor_polys = kDefaultCorridorPolys;  ///< The most polygons the corridor holds (read when the follower is
                                                 ///< made).
    u32 check_ahead = 8;                         ///< Polygons of the corridor checked for validity on every update.
    bool manual_traverse = false;  ///< The host plays off-mesh crossings and calls `CompleteTraversal` (else the
                                   ///< follower moves the agent).
    Vec3 snap_extents = Vec3(1.0f, 2.0f, 1.0f);  ///< How far from a place asked for a polygon may be.
};

/// Checks a configuration.
///
/// - Param config: the values to check.
/// - Returns: `Ok`, or `InvalidParam` for a number that is not finite, a speed, acceleration, turn rate, look-ahead,
///   stuck time or traverse speed that is not over 0, a ratio outside (0, 1], an arrival radius or distance below 0,
///   extents below 0, or a count of 0 for `check_ahead` or `topology_budget`.
/// - Fails: `InvalidParam` as above.
Status Validate(const FollowerConfig& config);

/// What a follower is doing.
enum class FollowState : u8
{
    Idle,        ///< No target.
    Following,   ///< Walking the path.
    Traversing,  ///< Crossing an off-mesh link.
    Arrived,     ///< At the target.
    Blocked,     ///< Stopped short: the target cannot be reached (a partial path ended) or no headway was made.
    Failed,      ///< The path could not be kept (a replan found nothing, or a rule was off).
};

/// A crossing in progress.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct Traversal
{
    u32 user_id = 0;      ///< The user id of the link.
    Vec3 start;           ///< Where the crossing starts.
    Vec3 end;             ///< Where it lands.
    f32 progress = 0.0f;  ///< 0 to 1 while the follower moves the agent itself.
};

/// A single agent walking a path to a target. Update it with a fixed step (the physics step), and the same inputs
/// give the same positions.
///
/// - Thread-safety: thread-compatible; calls take the query and the filter so nothing is kept across calls.
/// - Ownership: owns its corridor and state.
class PathFollower
{
public:
    /// Makes a follower with a configuration.
    ///
    /// - Param config: valid (`Validate`); an invalid one is replaced by the defaults.
    /// - Fails: never.
    explicit PathFollower(const FollowerConfig& config = FollowerConfig());

    /// Replaces the configuration.
    ///
    /// - Param config: the new one.
    /// - Returns: `Ok`, or `InvalidParam` (and nothing changes).
    /// - Fails: as the return says.
    Status SetConfig(const FollowerConfig& config);

    /// Puts the agent on the mesh near a place and clears its target.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param pos: where to stand; finite.
    /// - Returns: `Ok`; `NotFound` when no polygon the filter passes is within `snap_extents`; `InvalidParam`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status Place(NavMeshQuery& query, const Filter& filter, const Vec3& pos);

    /// Sets the target and searches the route.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param target: the wanted place; snapped onto a polygon within `snap_extents`.
    /// - Returns: `Ok`; `PartialPath` when no route exists (the agent walks to the nearest place and then reports
    ///   `Blocked`); `OutOfNodes` when the search ran out (the agent follows what was found); `NotFound` when the
    ///   target has no polygon near it; `InvalidParam` before `Place` or for a bad value. After an error the state is
    ///   `Idle`.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status SetTarget(NavMeshQuery& query, const Filter& filter, const Vec3& target);

    /// Moves the target of a walk in progress: a move of more than `replan_distance` searches again (with
    /// `kReplanTargetMoved`), a smaller one only moves the end of the corridor.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param target: the new target.
    /// - Returns: as `SetTarget`.
    /// - Ownership: nothing is kept.
    /// - Fails: as `SetTarget`.
    Status MoveTarget(NavMeshQuery& query, const Filter& filter, const Vec3& target);

    /// Moves the agent one step.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param dt: seconds, over 0 and at most 0.25; use the same step every time.
    /// - Returns: the state after the step.
    /// - Ownership: nothing is kept.
    /// - Fails: a bad `dt` changes nothing and returns the state.
    FollowState Update(NavMeshQuery& query, const Filter& filter, f32 dt);

    /// Does the first half of `Update`: replans and checks the corridor, starts off-mesh crossings and works out how
    /// the agent wants to move, but does not move it. `PreferredVelocity` then gives that velocity, and `Advance`
    /// moves the agent by the velocity the host chose (after avoiding others, say). `Update` is the two calls with the
    /// preferred velocity.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param dt: seconds, over 0 and at most 0.25; use the same step every time.
    /// - Returns: the state after the call; the agent is ready to be advanced only while it is `Following`.
    /// - Ownership: nothing is kept.
    /// - Fails: a bad `dt` changes nothing and returns the state.
    FollowState Prepare(NavMeshQuery& query, const Filter& filter, f32 dt);

    /// Does the second half of `Update`: moves the agent for one step and settles arrival and being stuck.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param dt: the step given to `Prepare`.
    /// - Param velocity: the wanted velocity on the ground plane, or null for the preferred one. A velocity is never
    ///   carried past the start of an off-mesh link or past the end of the path.
    /// - Returns: the state after the step; the state unchanged when `Prepare` did not leave the agent ready.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    FollowState Advance(NavMeshQuery& query, const Filter& filter, f32 dt, const Vec3* velocity);

    /// Returns how the agent wants to move after `Prepare` (zero when it is not ready to move).
    ///
    /// - Fails: never.
    Vec3 PreferredVelocity() const { return ready_ ? heading_ * speed_ : Vec3(0.0f, 0.0f, 0.0f); }

    /// Takes a route that was searched elsewhere (a path service) and starts following it.
    ///
    /// - Param query: a query over the mesh.
    /// - Param target: the place the route was searched to.
    /// - Param target_poly: the polygon that holds it.
    /// - Param path: the polygons of the route; the agent's polygon may be anywhere in it (the part before is dropped).
    /// - Param status: how the search ended: `Ok`, `PartialPath` or `OutOfNodes`.
    /// - Returns: `Ok`; `InvalidParam` before `Place`, for an empty path or one that does not hold the agent's polygon
    ///   (the agent has left it: ask for another).
    /// - Ownership: the path is copied.
    /// - Fails: as the return says; nothing changes when the arguments are refused.
    Status AdoptPath(const NavMeshQuery& query, const Vec3& target, PolyRef target_poly, Span<const PolyRef> path,
                     Status status);

    /// Moves the agent along the surface toward a place without following a path, sliding along walls (a push by
    /// avoidance, or direct control). The state does not change.
    ///
    /// - Param query: a query over the mesh.
    /// - Param filter: the filter of the agent.
    /// - Param to: the wanted position; finite.
    /// - Returns: `Ok` (also when the search was cut short and the agent moved as far as found); `Stale` when the
    ///   agent's polygon is no longer valid; `InvalidParam` before `Place` or for a bad position.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status Slide(NavMeshQuery& query, const Filter& filter, const Vec3& to);

    /// Ends an off-mesh crossing the host played (`manual_traverse`).
    ///
    /// - Returns: `Ok`; `InvalidParam` when no crossing is in progress; `Stale` when the landing is not valid.
    /// - Ownership: nothing is kept.
    /// - Fails: as the return says.
    Status CompleteTraversal(const NavMeshQuery& query);

    /// Returns what the follower is doing.
    ///
    /// - Fails: never.
    FollowState State() const { return state_; }
    /// Returns where the agent is.
    ///
    /// - Fails: never.
    Vec3 Position() const
    {
        return state_ == FollowState::Traversing && !config_.manual_traverse ? trav_pos_ : corridor_.Position();
    }
    /// Returns how the agent moves now (zero when it stands or crosses a link).
    ///
    /// - Fails: never.
    Vec3 Velocity() const { return state_ == FollowState::Following ? heading_ * speed_ : Vec3(0.0f, 0.0f, 0.0f); }
    /// Returns the crossing in progress (meaningful in `Traversing`).
    ///
    /// - Fails: never.
    const Traversal& CurrentTraversal() const { return traversal_; }
    /// Returns the corridor.
    ///
    /// - Fails: never.
    const PathCorridor& Corridor() const { return corridor_; }
    /// Returns the configuration.
    ///
    /// - Fails: never.
    const FollowerConfig& Config() const { return config_; }

private:
    Status Plan(NavMeshQuery& query, const Filter& filter);

    FollowerConfig config_;
    PathCorridor corridor_;
    FollowState state_ = FollowState::Idle;
    Vec3 target_;
    Vec3 planned_target_;
    PolyRef target_poly_;
    Vec3 heading_ = Vec3(0.0f, 0.0f, 0.0f);
    f32 speed_ = 0.0f;
    f32 stuck_ = 0.0f;
    u32 blocked_replans_ = 0;
    u32 updates_ = 0;
    bool partial_ = false;
    bool cut_replanned_ = false;  // a replan for a cut corridor was made at cut_pos_
    Vec3 cut_pos_;
    bool placed_ = false;
    bool ready_ = false;  // `Prepare` left the agent ready to move
    bool at_end_ = false;
    f32 remaining_ = 0.0f;
    PolyRef trav_end_poly_;
    Vec3 trav_pos_;
    f32 trav_elapsed_ = 0.0f;
    f32 trav_duration_ = 0.0f;
    Traversal traversal_;
    Vector<StraightPoint> corners_;
};

}  // namespace vse::nav
