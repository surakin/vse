#pragma once

//! The vocabulary of navigation: who walks (an agent type), what the ground is (an area) and what a query may cross
//! (a filter). Design: `docs/superpowers/specs/2026-12-16-navigation-design.md`; guide: `docs/guide/navigation.md`.

#include "math/vector.h"
#include "navigation/refs.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The most agent types one mesh is baked for.
inline constexpr u32 kMaxAgentTypes = 8;

/// The number of area ids: 0 to 63.
inline constexpr u32 kMaxAreas = 64;

/// The kind of ground a polygon is: an index into a filter's cost table. Area 0 is not walkable and never appears in
/// a mesh; the named areas below are the engine's, ids from `kFirstUserArea` are the game's.
using AreaId = u8;

inline constexpr AreaId kAreaNotWalkable = 0;  ///< Nothing can stand here.
inline constexpr AreaId kAreaGround = 1;       ///< Plain ground: the area of a surface nobody painted.
inline constexpr AreaId kAreaWater = 2;        ///< Water an agent can wade through, usually at a higher cost.
inline constexpr AreaId kAreaRoad = 3;         ///< A road or a path, usually at a lower cost.
inline constexpr AreaId kAreaDoor = 4;         ///< The floor of a doorway (an off-mesh link or a door can close it).
inline constexpr AreaId kAreaJump = 5;         ///< The ground of an off-mesh jump or drop.
inline constexpr AreaId kFirstUserArea = 8;    ///< The first id a game defines for itself; up to 63.

/// The flags of a polygon, ORed in 16 bits: what an agent has to be able to do to use it. A filter includes and
/// excludes by flag. The bits below are the engine's; the high eight are the game's.
inline constexpr u16 kFlagWalk = 1u << 0;      ///< Walking.
inline constexpr u16 kFlagSwim = 1u << 1;      ///< Wading or swimming.
inline constexpr u16 kFlagDoor = 1u << 2;      ///< Through a door (a closed door clears it).
inline constexpr u16 kFlagJump = 1u << 3;      ///< Across a jump or a drop.
inline constexpr u16 kFlagDisabled = 1u << 4;  ///< Switched off at run time (a link that is closed).
inline constexpr u16 kFlagUser = 1u << 8;      ///< The first of the game's own flag bits (8 to 15).
inline constexpr u16 kAllFlags = 0xFFFFu;      ///< Every flag, for a filter that includes everything.

/// How an agent is shaped and what ground it can take. A mesh is baked for each agent type it serves; a query names the
/// type through its filter.
///
/// The numbers are in metres and degrees. `Validate` states what is accepted.
///
/// - Thread-safety: thread-compatible plain data.
struct AgentType
{
    f32 radius = 0.5f;     ///< The radius of the agent's body: the walkable surface is pulled in by it from walls.
    f32 height = 2.0f;     ///< The height of the agent's body: a surface with less headroom is not walkable.
    f32 max_climb = 0.9f;  ///< The tallest step the agent climbs.
    f32 max_slope_degrees = 45.0f;  ///< The steepest slope the agent walks, from 0 to 90 degrees (exclusive of 90).
    f32 max_drop = 3.0f;            ///< The farthest the agent drops from a ledge by a generated jump link (0: none).
};

/// The most off-mesh links added to one mesh over its life (ids are not reused).
inline constexpr u32 kMaxOffMeshLinks = 65535;

/// A connection that is not ground: a jump across a gap, a drop from a ledge, a ladder, a door. The agent walks to the
/// start, crosses (the mover's business: jump, climb, open) and walks on from the end.
///
/// The endpoints snap to the nearest polygon of the agent type's mesh within `radius` on the ground plane and twice the
/// agent's climb in height; a link whose endpoint is not near a surface is refused.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct OffMeshLink
{
    Vec3 start;               ///< Where the agent steps onto the link.
    Vec3 end;                 ///< Where it lands.
    f32 radius = 0.5f;        ///< How far from the endpoints a surface may be (and the agent may start): 0 to 100.
    bool two_way = false;     ///< Whether it can be crossed from `end` to `start` as well.
    AreaId area = kAreaJump;  ///< The area the crossing costs by (not `kAreaNotWalkable`).
    u16 flags = kFlagJump;    ///< The flags a filter reads; not `kFlagDisabled` (switch a link off with the mesh).
    u32 user_id = 0;          ///< The game's number for it, handed back in a straight path (0 for none).
};

/// The smallest agent radius `Validate` accepts, in metres: a number outside the limits is refused so the bake's
/// integer arithmetic stays in range.
inline constexpr f32 kMinAgentRadius = 0.01f;

/// The largest agent radius `Validate` accepts, in metres.
inline constexpr f32 kMaxAgentRadius = 100.0f;

/// The smallest agent height `Validate` accepts, in metres.
inline constexpr f32 kMinAgentHeight = 0.05f;

/// The largest agent height `Validate` accepts, in metres.
inline constexpr f32 kMaxAgentHeight = 1000.0f;

/// Checks an agent type.
///
/// - Param agent: the type to check.
/// - Returns: `Ok`, or `InvalidParam` when a number is not finite or outside its range: the radius and the height must
///   be within `kMin...` and `kMax...` above, the climb from 0 up to the height, the slope from 0 to under 90 degrees
///   and the drop not negative and at most 1000.
/// - Fails: `InvalidParam` as above.
Status Validate(const AgentType& agent);

/// Checks an off-mesh link.
///
/// - Param link: the link to check.
/// - Returns: `Ok`, or `InvalidParam` when a position is not finite, the radius is not in (0, 100], the area is
///   `kAreaNotWalkable` or `kMaxAreas` and over, or the flags hold `kFlagDisabled`.
/// - Fails: `InvalidParam` as above.
Status Validate(const OffMeshLink& link);

/// Returns the cosine of an agent's steepest walkable slope: a triangle is walkable when the Y component of its unit
/// normal is at least this. Computed once per bake with `Cos`, never per triangle.
///
/// - Param agent: a valid agent type.
/// - Returns: a number in (0, 1].
/// - Fails: never; an invalid slope gives 0.
f32 WalkableCosine(const AgentType& agent);

/// What a query may cross and what it costs: polygons are used when their flags pass the include and exclude masks,
/// and each area has a cost per metre.
///
/// A new filter includes every flag but `kFlagDisabled`, excludes none and costs 1 everywhere.
///
/// - Thread-safety: thread-compatible plain data.
struct Filter
{
    u16 include_flags = static_cast<u16>(kAllFlags & ~kFlagDisabled);  ///< A polygon needs at least one of these.
    u16 exclude_flags = 0;                                             ///< A polygon with any of these is never used.
    u8 agent_type = 0;  ///< The index of the agent type whose mesh the query uses, below `kMaxAgentTypes`.
    f32 area_cost[kMaxAreas] =
        {};  ///< The cost per metre of each area; read through `AreaCost`, set through `SetAreaCost`.

    /// Makes the default filter: every area costs 1.
    Filter();

    /// Sets the cost of an area.
    ///
    /// - Param area: below `kMaxAreas`.
    /// - Param cost: finite and positive (a cost under 1 is allowed and makes the search heuristic scale down).
    /// - Returns: `Ok`, or `InvalidParam`; nothing changes on a failure.
    /// - Fails: `InvalidParam` as above.
    Status SetAreaCost(AreaId area, f32 cost);

    /// Returns the cost per metre of an area; 1 for an id out of range.
    ///
    /// - Fails: never.
    f32 AreaCost(AreaId area) const;

    /// Returns the smallest cost of any walkable area (1 to 63), which the search multiplies its heuristic by to keep
    /// it admissible.
    ///
    /// - Fails: never.
    f32 MinAreaCost() const;

    /// Returns whether a polygon with these flags may be used: it has an included flag and no excluded one.
    ///
    /// - Fails: never.
    bool Passes(u16 flags) const { return (flags & include_flags) != 0 && (flags & exclude_flags) == 0; }

    /// Checks the filter: the agent type below `kMaxAgentTypes` and every cost finite and positive.
    ///
    /// - Returns: `Ok` or `InvalidParam`.
    /// - Fails: `InvalidParam` as above.
    Status Validate() const;
};

}  // namespace vse::nav
