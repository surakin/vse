#pragma once

//! The navigation settings: the query budget, the agent limit, the tile rebuild rate, the tile memory budget and the
//! debug draw switch, declared with `settings::Registry` (never read with `getenv`).

#include "settings/registry.h"
#include "types.h"

namespace vse::nav
{

/// The values of the navigation settings, with the defaults the registry declares.
///
/// - Thread-safety: thread-compatible plain data.
struct NavConfig
{
    u32 query_budget_nodes = 2000;    ///< The most node expansions all path queries share in one frame.
    u32 max_agents = 1024;            ///< The most agents a crowd holds.
    u32 tile_rebuilds_per_frame = 2;  ///< The most tiles rebuilt in one frame after an obstacle changes.
    u32 tile_memory_mb = 256;         ///< The memory the mesh's tiles may take before unneeded ones are evicted.
    bool debug_draw = false;          ///< Whether the navigation debug layers are drawn.
};

/// Declares the navigation settings, each with an environment variable and a flag.
///
/// They are `nav.query_budget_nodes`, `nav.max_agents`, `nav.tile_rebuilds_per_frame`, `nav.tile_memory_mb` and
/// `nav.debug_draw`.
///
/// - Param registry: the registry to declare them in; not null.
/// - Ownership: borrowed for the call.
/// - Fails: never.
void RegisterNavSettings(settings::Registry* registry);

/// Reads the navigation settings from a registry.
///
/// - Param registry: a registry in which `RegisterNavSettings` was called; a setting that is missing keeps its
///   default.
/// - Returns: the config.
/// - Fails: never.
NavConfig NavConfigFromSettings(const settings::Registry& registry);

}  // namespace vse::nav
