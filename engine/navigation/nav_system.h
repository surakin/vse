#pragma once

//! The navigation system: it turns entities that carry navigation components into a crowd, obstacles in the tile cache
//! and off-mesh links in the mesh, steps the crowd with a fixed time step and writes the result back to the entities.

#include "containers/span.h"
#include "containers/vector.h"
#include "ecs/entity.h"
#include "ecs/world.h"
#include "jobs/scheduler.h"
#include "navigation/nav_cache.h"
#include "navigation/nav_components.h"
#include "navigation/nav_crowd.h"
#include "navigation/nav_mesh.h"
#include "storage/identity.h"
#include "types.h"

namespace vse::nav
{

/// What happened to an agent, told at the end of an update.
enum class NavEventKind : u8
{
    Arrived = 0,    ///< The agent reached its goal.
    Blocked = 1,    ///< The agent stopped short: no route reaches the goal, or it made no headway.
    PathFailed = 2  ///< The agent's path could not be kept or found.
};

/// An event of an agent.
///
/// - Thread-safety: thread-compatible plain data.
struct NavEvent
{
    NavEventKind kind = NavEventKind::Arrived;  ///< What happened.
    ecs::Entity entity;                         ///< The agent's entity.
};

/// The settings of a `NavSystem`.
///
/// - Thread-safety: thread-compatible plain data.
struct NavSystemConfig
{
    CrowdConfig crowd;              ///< The crowd's own configuration.
    f32 fixed_step = 1.0f / 60.0f;  ///< The crowd's time step in seconds (0.001 to 0.25).
    u32 max_steps = 4;              ///< The most steps one `Update` runs; time beyond them is dropped.
    f32 goal_move_distance = 0.5f;  ///< An entity goal that moved less than this keeps the agent's route.
    f32 resync_distance = 1.0f;     ///< A controller-driven agent farther than this from its entity is placed again.
    bool spatial = true;            ///< Give agents and obstacles bounds and a gameplay-set membership.
};

/// Drives navigation from components.
///
/// An `Update` does, in this order and always with entities in id order: it picks up the entities that carry a
/// `NavAgent` (adding the agent to the crowd, or removing it when the entity or the component is gone, or placing it
/// again when the component changed), gives each agent its goal from its `NavGoal`, brings the tile cache's obstacles
/// and the mesh's off-mesh links in line with the `NavObstacle` and `NavLinkPoints` entities, runs the crowd for the
/// whole fixed steps the time holds, and writes positions (kinematic agents), `NavAgentState` and the events back. The
/// world state after any number of updates is the same at any thread count.
///
/// - Thread-safety: thread-compatible; owner thread only, and not from a job.
/// - Ownership: owns its crowd; borrows the mesh, the scheduler, the tile cache and the key index, which must outlive
/// it.
class NavSystem
{
public:
    /// Makes the system.
    ///
    /// - Param mesh: the mesh the agents walk; not null; links are added to it.
    /// - Param scheduler: the job scheduler, or null to run on the calling thread (the results are the same).
    /// - Param config: the settings.
    /// - Ownership: borrows the mesh and the scheduler.
    NavSystem(NavMesh* mesh, jobs::Scheduler* scheduler, const NavSystemConfig& config);
    NavSystem(const NavSystem&) = delete;
    NavSystem& operator=(const NavSystem&) = delete;

    /// Gives the system the tile cache that obstacles go to; without one `NavObstacle` does nothing. The cache is
    /// updated by `Update` (tiles rebuilt at its own rate).
    ///
    /// - Param cache: a cache of the mesh, or null.
    /// - Ownership: borrowed; it must outlive the system.
    /// - Fails: never.
    void SetTileCache(TileCache* cache) { cache_ = cache; }
    /// Gives the system the index that finds the entity a goal names by key; without one an `Entity` goal does
    /// nothing.
    ///
    /// - Param keys: an index synced with the world, or null.
    /// - Ownership: borrowed; it must outlive the system.
    /// - Fails: never.
    void SetKeyIndex(const storage::KeyIndex* keys) { keys_ = keys; }

    /// Runs one update.
    ///
    /// - Param world: the ECS world; not iterated by the caller.
    /// - Param dt: the time since the last update, in seconds; finite and not negative.
    /// - Returns: the number of fixed steps the crowd ran.
    /// - Aborts: called while the world is being iterated.
    /// - Fails: a `dt` that is not finite or is negative runs no step.
    u32 Update(ecs::World& world, f32 dt);

    /// Returns the events of the last update, in the order of the entities; they stay until the next update or
    /// `ClearEvents`.
    ///
    /// - Fails: never.
    Span<const NavEvent> Events() const { return Span<const NavEvent>(events_.Data(), events_.Size()); }
    /// Forgets the events.
    ///
    /// - Fails: never.
    void ClearEvents() { events_.Clear(); }

    /// Returns the crowd.
    ///
    /// - Fails: never.
    Crowd& GetCrowd() { return crowd_; }
    /// Returns the crowd.
    ///
    /// - Fails: never.
    const Crowd& GetCrowd() const { return crowd_; }
    /// Returns the number of agents the crowd holds for entities.
    ///
    /// - Fails: never.
    u32 AgentCount() const { return static_cast<u32>(agents_.Size()); }
    /// Returns the number of entities refused in the last update (a bad component, a full crowd, or no polygon near an
    /// agent).
    ///
    /// - Fails: never.
    u32 Rejected() const { return rejected_; }
    /// Returns the crowd id of an entity's agent.
    ///
    /// - Param entity: an entity.
    /// - Returns: the id, or 0 for an entity that has no agent.
    /// - Fails: never.
    u32 AgentOf(ecs::Entity entity) const;
    /// Returns a hash of every agent's entity, state, position and velocity in entity order.
    ///
    /// - Fails: never.
    u64 StateHash() const;

private:
    struct Tracked
    {
        ecs::Entity entity;
        u32 id = 0;
        NavAgent params;
        bool has_goal = false;
        bool arrived = false;
        f32 stop = 0.0f;
        bool goal_failed = false;
        Vec3 target = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 goal = Vec3(0.0f, 0.0f, 0.0f);
        CrowdState last = CrowdState::Idle;
    };
    struct TrackedObstacle
    {
        ecs::Entity entity;
        u32 id = 0;
        NavObstacle shape;
        Vec3d at;
        Vec3 forward = Vec3(0.0f, 0.0f, 1.0f);
    };
    struct TrackedLink
    {
        ecs::Entity entity;
        u32 id = 0;
        NavLinkPoints def;
    };

    void SyncAgents(ecs::World& world);
    void SyncObstacles(ecs::World& world);
    void SyncLinks(ecs::World& world);
    void WriteBack(ecs::World& world);
    bool GoalPoint(ecs::World& world, const NavGoal& goal, const Vec3& from, Vec3* out, Vec3* place) const;
    Tracked* FindTracked(ecs::Entity entity);

    NavMesh* mesh_;
    NavSystemConfig config_;
    Crowd crowd_;
    TileCache* cache_ = nullptr;
    const storage::KeyIndex* keys_ = nullptr;
    Vector<Tracked> agents_;  // sorted by entity
    Vector<TrackedObstacle> obstacles_;
    Vector<TrackedLink> links_;
    Vector<NavEvent> events_;
    f32 accumulated_ = 0.0f;
    u32 rejected_ = 0;
};

}  // namespace vse::nav
