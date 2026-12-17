// The navigation bindings: scripts ask the navigation mesh where things are and send agents walking. This is a separate
// target above `script` and `navigation` (layer 14), so `script` never includes `navigation`; the host registers the
// bindings, the command kinds and the services below with a [[script::ScriptRuntime]] (docs/guide/scripting.md,
// "Navigation").
//
// The frame order is fixed:
//
//  1. the script phase: scripts read the mesh and the agents as of the tick start (the mesh does not change while
//     scripts run, so a query is safe from every partition at once) and record commands;
//  2. the merge: the commands change the navigation components (`NavGoal`, `NavObstacle`, `NavLinkPoints`);
//  3. `nav::NavSystem::Update`: the crowd follows the components;
//  4. `EmitNavEvents`: arrivals, blocked agents and failed paths reach the scripts at the start of the next script
//     phase.
//
// A script therefore sees where the agents were at the tick start, and what it asks for happens in the next update.
#pragma once

#include "navigation/nav_mesh.h"
#include "navigation/nav_system.h"
#include "script/bindings.h"
#include "script/component_catalog.h"
#include "script/merge.h"
#include "script/script_runtime.h"
#include "script/service_slots.h"
#include "types.h"

namespace vse::script_navigation
{

/// The command kinds the navigation bindings record (ids the other kinds do not use).
///
/// - Thread-safety: thread-compatible plain data.
enum NavCommandKind : u16
{
    kCommandNavSetGoal = 140,      ///< `nav.set_goal`, `nav.walk_to`: puts a point goal on the entity.
    kCommandNavStop = 141,         ///< `nav.stop`: the entity has no goal.
    kCommandNavSetObstacle = 142,  ///< `nav.set_obstacle_enabled`.
    kCommandNavSetLink = 143,      ///< `nav.set_link_enabled`.
};

/// What the navigation bindings need: put its address in `MergeServices::extensions[script::kServiceNavigation]`.
///
/// - Thread-safety: thread-compatible plain data; scripts read the mesh during the script phase, the system changes it
///   outside it.
/// - Ownership: borrows the mesh; it must outlive the runtime.
struct NavScriptServices
{
    /// The mesh the queries read; not null.
    const nav::NavMesh* mesh = nullptr;
    /// The most queries (`find_path`, `raycast`, `nearest_point`, `random_point`) one entity may make in a tick; a
    /// script over it gets an error.
    u32 max_queries_per_entity = 8;
    /// The most node expansions one `find_path` may spend, and its node pool.
    u32 max_path_nodes = 2048;
};

/// Makes `component.set/add` check the navigation components with their `Validate` functions, so a script gets the
/// error at the call. The components are registered by `nav::RegisterNavComponents`.
///
/// - Param catalog: the catalog scripts use; not null; call before it is frozen.
/// - Ownership: borrowed for the call.
/// - Fails: never.
void RegisterNavValidators(script::ComponentCatalog* catalog);

/// Registers the commands that apply the navigation writes at the merge (kinds 140 to 143).
///
/// - Param kinds: the runtime's table ([[script::ScriptRuntime::Kinds]]); not null.
/// - Returns: false when an id is taken.
/// - Ownership: borrowed for the call.
/// - Fails: returns false, as described.
bool RegisterNavCommandKinds(script::CommandKindTable* kinds);

/// Adds the `nav.*` functions: the writes (`set_goal`, `walk_to`, `stop`, `set_obstacle_enabled`, `set_link_enabled`:
/// `world-write`; they change the agent's components at the merge) and the reads (`find_path`, `nearest_point`,
/// `raycast`, `random_point`, `agent_state`: `world-read`, against the tick-start mesh and agents).
///
/// - Param registry: the registry to add to; not null.
/// - Returns: true when all were added.
/// - Ownership: borrowed for the call.
/// - Fails: returns false when a name is taken.
bool RegisterNavBindings(script::BindingRegistry* registry);

/// The names of the events, for a host that subscribes natively.
inline constexpr const char* kEventNavArrived = "on_nav_arrived";         ///< The agent reached its goal.
inline constexpr const char* kEventNavBlocked = "on_nav_blocked";         ///< The agent stopped short of its goal.
inline constexpr const char* kEventNavPathFailed = "on_nav_path_failed";  ///< No path could be found or kept.

/// What an emit pass did.
///
/// - Thread-safety: thread-compatible plain data.
struct NavEventReport
{
    u32 emitted = 0;    ///< Events put on the bus.
    u32 unhandled = 0;  ///< Events skipped because the entity has no handler for them.
};

/// Puts the events of the last `NavSystem::Update` on the runtime's event bus, to the entity they are about, when it
/// listens (`ScriptRuntime::HasHandler`). The payload is an empty map.
///
/// Call it after the update and before the next script tick, from the thread that runs them.
///
/// - Param system: the system whose events are read.
/// - Param runtime: the runtime whose bus receives them.
/// - Returns: the counts.
/// - Thread-safety: thread-compatible; not while a script tick runs.
/// - Ownership: borrows both for the call; nothing is kept.
/// - Fails: never.
NavEventReport EmitNavEvents(const nav::NavSystem& system, script::ScriptRuntime* runtime);

}  // namespace vse::script_navigation
