// The navigation settings (Phase 30 Day 542): declared with their defaults, read back, and bounded.
#include <catch2/catch_test_macros.hpp>

#include "navigation/nav_settings.h"
#include "settings/registry.h"
#include "settings/setting.h"
#include "string_view.h"

using namespace vse;
using namespace vse::nav;

TEST_CASE("Settings: the navigation settings are declared and read back", "[nav][settings]")
{
    settings::Registry registry;
    RegisterNavSettings(&registry);
    const NavConfig config = NavConfigFromSettings(registry);
    CHECK(config.query_budget_nodes == 2000);
    CHECK(config.max_agents == 1024);
    CHECK(config.tile_rebuilds_per_frame == 2);
    CHECK(config.tile_memory_mb == 256);
    CHECK(!config.debug_draw);
    for (const char* name : {"nav.query_budget_nodes", "nav.max_agents", "nav.tile_rebuilds_per_frame",
                             "nav.tile_memory_mb", "nav.debug_draw"})
    {
        CHECK(registry.Find(StringView(name)).IsValid());
    }
}

TEST_CASE("Settings: a registry without the navigation settings gives the defaults", "[nav][settings]")
{
    settings::Registry registry;
    const NavConfig config = NavConfigFromSettings(registry);
    const NavConfig defaults;
    CHECK(config.query_budget_nodes == defaults.query_budget_nodes);
    CHECK(config.max_agents == defaults.max_agents);
    CHECK(config.tile_rebuilds_per_frame == defaults.tile_rebuilds_per_frame);
    CHECK(config.tile_memory_mb == defaults.tile_memory_mb);
    CHECK(config.debug_draw == defaults.debug_draw);
}
