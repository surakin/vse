#include "navigation/nav_settings.h"

#include "settings/setting.h"
#include "string_view.h"

namespace vse::nav
{

void RegisterNavSettings(settings::Registry* registry)
{
    settings::SettingDesc budget = settings::MakeInt("nav.query_budget_nodes", 2000, 16, 1000000);
    budget.env = "ENGINE_NAV_QUERY_BUDGET_NODES";
    budget.flag = "nav-query-budget-nodes";
    budget.label = "Path query budget";
    budget.description =
        "the most node expansions the path queries share in one frame; a longer search resumes next frame";
    budget.group = "navigation";
    registry->Register(budget);
    settings::SettingDesc agents = settings::MakeInt("nav.max_agents", 1024, 1, 65536);
    agents.env = "ENGINE_NAV_MAX_AGENTS";
    agents.flag = "nav-max-agents";
    agents.label = "Crowd size";
    agents.description = "the most agents one crowd holds";
    agents.group = "navigation";
    registry->Register(agents);
    settings::SettingDesc rebuilds = settings::MakeInt("nav.tile_rebuilds_per_frame", 2, 1, 64);
    rebuilds.env = "ENGINE_NAV_TILE_REBUILDS_PER_FRAME";
    rebuilds.flag = "nav-tile-rebuilds-per-frame";
    rebuilds.label = "Tile rebuilds per frame";
    rebuilds.description = "the most navigation tiles rebuilt in one frame after an obstacle appears or goes";
    rebuilds.group = "navigation";
    registry->Register(rebuilds);
    settings::SettingDesc memory = settings::MakeInt("nav.tile_memory_mb", 256, 1, 65536);
    memory.env = "ENGINE_NAV_TILE_MEMORY_MB";
    memory.flag = "nav-tile-memory-mb";
    memory.label = "Navigation memory";
    memory.description = "the memory in megabytes the mesh's tiles may take before tiles nobody needs are dropped";
    memory.group = "navigation";
    memory.flags = settings::kAdvanced;
    registry->Register(memory);
    settings::SettingDesc draw = settings::MakeBool("nav.debug_draw", false);
    draw.env = "ENGINE_NAV_DEBUG_DRAW";
    draw.flag = "nav-debug-draw";
    draw.label = "Draw navigation";
    draw.description = "draw the navigation mesh, the paths and the agents' radii";
    draw.group = "navigation";
    registry->Register(draw);
}

NavConfig NavConfigFromSettings(const settings::Registry& registry)
{
    NavConfig config;
    const settings::SettingId budget = registry.Find(StringView("nav.query_budget_nodes"));
    if (budget.IsValid())
    {
        config.query_budget_nodes = static_cast<u32>(settings::Setting<i64>(registry, budget).Get());
    }
    const settings::SettingId agents = registry.Find(StringView("nav.max_agents"));
    if (agents.IsValid())
    {
        config.max_agents = static_cast<u32>(settings::Setting<i64>(registry, agents).Get());
    }
    const settings::SettingId rebuilds = registry.Find(StringView("nav.tile_rebuilds_per_frame"));
    if (rebuilds.IsValid())
    {
        config.tile_rebuilds_per_frame = static_cast<u32>(settings::Setting<i64>(registry, rebuilds).Get());
    }
    const settings::SettingId memory = registry.Find(StringView("nav.tile_memory_mb"));
    if (memory.IsValid())
    {
        config.tile_memory_mb = static_cast<u32>(settings::Setting<i64>(registry, memory).Get());
    }
    const settings::SettingId draw = registry.Find(StringView("nav.debug_draw"));
    if (draw.IsValid())
    {
        config.debug_draw = settings::Setting<bool>(registry, draw).Get();
    }
    return config;
}

}  // namespace vse::nav
