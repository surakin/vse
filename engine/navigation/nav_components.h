#pragma once

//! The navigation components: what an entity carries to walk, to be walked around or to join two places, registered
//! with the component registry so scenes save and load them. `NavSystem` (`nav_system.h`) turns them into a crowd, the
//! mesh's off-mesh links and the tile cache's obstacles.

#include "ecs/entity.h"
#include "math/geometry.h"
#include "math/vector.h"
#include "navigation/nav_crowd.h"
#include "navigation/status.h"
#include "storage/component_registry.h"
#include "storage/entity_ref.h"
#include "types.h"

namespace vse::nav
{

/// The stable ids of the navigation components. Never change or reuse one.
enum NavComponentId : u32
{
    kNavMeshRefId = 140,    ///< `NavMeshRef`: stored.
    kNavAgentId = 141,      ///< `NavAgent`: stored.
    kNavGoalId = 142,       ///< `NavGoal`: stored.
    kNavObstacleId = 143,   ///< `NavObstacle`: stored.
    kNavLinkId = 144,       ///< `NavLinkPoints`: stored.
    kNavAgentStateId = 145  ///< `NavAgentState`: derived by `NavSystem`.
};

/// The navigation mesh a world or a zone uses: the id of its blob. The host loads the mesh the id names; the system
/// itself works on the mesh it was given.
///
/// - Thread-safety: thread-compatible plain data.
struct NavMeshRef
{
    u64 asset = 0;  ///< The resource id of the navigation blob (0 for none).
};

/// How an agent's body moves.
enum class NavDrive : u8
{
    Kinematic = 0,  ///< The system moves the entity's transform along the mesh.
    Controller = 1  ///< The system only says where the agent wants to go (`NavAgentState::desired_velocity`); a
                    ///< character controller moves the entity (`navigation_physics`), and the system follows it.
};

/// An entity that walks the mesh. Its position is the entity's transform; its goal is a `NavGoal`.
///
/// - Thread-safety: thread-compatible plain data.
struct NavAgent
{
    u32 agent_type = 0;  ///< The agent type (its mesh), below `kMaxAgentTypes`.
    u16 include_flags = static_cast<u16>(kAllFlags & ~kFlagDisabled);  ///< The polygon flags it may walk on.
    u16 exclude_flags = 0;                                             ///< The polygon flags it never walks on.
    f32 radius = 0.3f;                                                 ///< Body radius for avoidance, metres.
    f32 max_speed = 3.5f;                                              ///< Metres per second.
    f32 max_accel = 8.0f;                                              ///< Metres per second squared.
    f32 neighbor_dist = 5.0f;                                          ///< How far it looks for other agents, metres.
    u32 max_neighbors = 10;                                            ///< How many it considers.
    f32 time_horizon = 2.0f;                                           ///< Seconds ahead it avoids others.
    f32 settle_radius = 0.6f;              ///< Within this of its goal, standing, it has arrived.
    f32 settle_time = 0.5f;                ///< Seconds of standing that count.
    NavDrive drive = NavDrive::Kinematic;  ///< Who moves the entity.
};

/// Checks an agent component.
///
/// - Returns: `Ok`, or `InvalidParam` for a number that is not finite or outside the ranges of `AvoidanceParams` and
///   `FollowerConfig`, or a drive that is not known.
/// - Fails: `InvalidParam` as above.
Status Validate(const NavAgent& agent);

/// Makes the crowd's parameters of an agent component.
///
/// - Param agent: a valid component.
/// - Returns: the parameters.
/// - Fails: never.
CrowdAgentParams ToCrowdParams(const NavAgent& agent);

/// What a goal names.
enum class NavGoalKind : u8
{
    None = 0,   ///< No goal: the agent stands.
    Point = 1,  ///< The place `point`.
    Entity = 2  ///< The place of the entity `target` (it is followed when it moves).
};

/// Where an agent wants to go.
///
/// - Thread-safety: thread-compatible plain data.
struct NavGoal
{
    NavGoalKind kind = NavGoalKind::Point;  ///< What the goal names.
    Vec3 point = Vec3(0.0f, 0.0f, 0.0f);    ///< The place, for `Point`.
    storage::EntityRef target;              ///< The entity, for `Entity` (by key, so it survives a save).
    f32 stop_distance = 0.0f;               ///< The agent has arrived when it is this near the goal (0: the crowd's own
                                            ///< arrival rule only); for `Entity` it is also how far from the target the
                                            ///< agent aims to stop.
};

/// Checks a goal component.
///
/// - Returns: `Ok`, or `InvalidParam` for a point that is not finite, a stop distance that is below 0 or not finite or
///   a kind that is not known.
/// - Fails: `InvalidParam` as above.
Status Validate(const NavGoal& goal);

/// The shape of a navigation obstacle.
enum class NavObstacleShape : u8
{
    Cylinder = 0,  ///< A cylinder of `radius` and `height` standing on the entity's position.
    Box = 1        ///< A box of `half_extents` centred on the entity's position, turned with its rotation about Y.
};

/// Something that blocks walking while it is enabled: the system cuts it out of the tiles it touches.
///
/// - Thread-safety: thread-compatible plain data.
struct NavObstacle
{
    NavObstacleShape shape = NavObstacleShape::Cylinder;  ///< The shape.
    f32 radius = 0.5f;                                    ///< Cylinder radius.
    f32 height = 2.0f;                                    ///< Cylinder height.
    Vec3 half_extents = Vec3(0.5f, 1.0f, 0.5f);           ///< Box half sizes.
    bool enabled = true;                                  ///< Whether it blocks now.
};

/// Checks an obstacle component.
///
/// - Returns: `Ok`, or `InvalidParam` for a size that is not finite or not above 0, or a shape that is not known.
/// - Fails: `InvalidParam` as above.
Status Validate(const NavObstacle& obstacle);

/// An off-mesh link carried by an entity: a jump, a ladder, a door or a drop between two places.
///
/// - Thread-safety: thread-compatible plain data.
struct NavLinkPoints
{
    Vec3 start = Vec3(0.0f, 0.0f, 0.0f);  ///< Where an agent steps onto the link (world space).
    Vec3 end = Vec3(0.0f, 0.0f, 0.0f);    ///< Where it lands.
    f32 radius = 0.5f;                    ///< How near its ends an agent must be to use it.
    u8 agent_type = 0;                    ///< The agent type the link is for.
    u8 area = kAreaGround;                ///< The area it costs by.
    bool two_way = true;                  ///< Whether it can be crossed both ways.
    bool enabled = true;                  ///< Whether it can be crossed now (a door open or shut).
    u32 user_id = 0;                      ///< The id a host plays the crossing by (0 for none).
};

/// Checks a link component.
///
/// - Returns: `Ok`, or `InvalidParam` for a position that is not finite or a radius or area the mesh refuses.
/// - Fails: `InvalidParam` as above.
Status Validate(const NavLinkPoints& link);

/// What the system tells about an agent: written by `NavSystem`, never saved.
///
/// - Thread-safety: thread-compatible plain data.
struct NavAgentState
{
    CrowdState state = CrowdState::Idle;             ///< What the crowd says it is doing.
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);          ///< How it moved in the last step.
    Vec3 desired_velocity = Vec3(0.0f, 0.0f, 0.0f);  ///< The velocity it wants (what a controller is given).
};

/// Registers the navigation components with a registry: the stored ones with their fields, `NavAgentState` flagged
/// derived.
///
/// - Param registry: the registry to fill.
/// - Returns: whether every registration succeeded.
/// - Ownership: borrowed for the call.
/// - Fails: returns false when an id, name or type is registered already.
bool RegisterNavComponents(storage::ComponentRegistry* registry);

}  // namespace vse::nav
