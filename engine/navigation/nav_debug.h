#pragma once

//! Drawing the navigation mesh and the agents as line segments (the same `spatial::DebugLine` as the spatial and
//! physics drawings). The module holds no renderer type: a program turns the lines into a line pass. Polygons are drawn
//! as outlines, coloured by area.

#include "containers/span.h"
#include "containers/vector.h"
#include "navigation/nav_crowd.h"
#include "navigation/nav_mesh.h"
#include "spatial/spatial_debug.h"
#include "types.h"

namespace vse::nav
{

/// Colors of the drawing (0xAABBGGRR).
inline constexpr u32 kDebugTileColor = 0xFF804020u;      ///< The box of a tile.
inline constexpr u32 kDebugPortalColor = 0xFF20E0FFu;    ///< A polygon edge that continues in another tile.
inline constexpr u32 kDebugDetailColor = 0xFF606060u;    ///< An edge of the detail mesh.
inline constexpr u32 kDebugLinkColor = 0xFFFF40FFu;      ///< An off-mesh link, from its start to its end.
inline constexpr u32 kDebugLinkOffColor = 0xFF303030u;   ///< A link that is closed.
inline constexpr u32 kDebugAgentColor = 0xFFE0E0E0u;     ///< The circle of an agent.
inline constexpr u32 kDebugVelocityColor = 0xFF40FF40u;  ///< An agent's velocity.
inline constexpr u32 kDebugWantedColor = 0xFF40C0FFu;    ///< The velocity an agent wants.
inline constexpr u32 kDebugGoalColor = 0xFF2020FFu;      ///< The line from an agent to its goal.

/// The colour of an area's polygons: ground blue-grey, water blue, road tan, the others spread by number.
///
/// - Param area: an area id.
/// - Returns: the colour, 0xAABBGGRR.
/// - Fails: never.
u32 DebugAreaColor(AreaId area);

/// What `DebugDraw` draws; each layer has its own flag.
///
/// - Thread-safety: thread-compatible plain data.
struct NavDebugOptions
{
    bool polygons = true;          ///< The outline of each polygon, in its area's colour.
    bool portals = true;           ///< The edges that continue into another tile.
    bool detail = false;           ///< The edges of the detail triangles.
    bool tiles = false;            ///< The box of each tile.
    bool links = true;             ///< Each off-mesh link as a line from its start to its end.
    bool agents = true;            ///< A circle of `agent_radius` round each agent.
    bool velocities = true;        ///< Each agent's velocity and its wanted velocity.
    bool goals = true;             ///< A line from each agent that has a goal to it.
    f32 agent_radius = 0.3f;       ///< The radius of an agent's circle, in metres.
    f32 lift = 0.05f;              ///< How far above the surface the outlines are drawn, in metres.
    u32 agent_type = 0xFFFFFFFFu;  ///< Draw only this agent type's tiles and links (all when out of range).
    u32 max_lines = 200000;        ///< Stops adding lines past this many.
};

/// Appends the line segments that show the mesh and the agents.
///
/// - Param mesh: the mesh.
/// - Param options: what to draw.
/// - Param agents: the agents to draw (read from the crowd by the caller); may be empty.
/// - Param lines: the vector the segments are appended to.
/// - Returns: the number of segments appended.
/// - Thread-safety: thread-compatible; not while the mesh changes.
/// - Ownership: `lines` belongs to the caller; nothing is kept.
/// - Fails: never.
u32 DebugDraw(const NavMesh& mesh, const NavDebugOptions& options, Span<const CrowdAgentView> agents,
              Vector<spatial::DebugLine>* lines);

}  // namespace vse::nav
