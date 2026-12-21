// The particle settings (Phase 31 Day 570): declared with their defaults, read back, and bounded.
#include <catch2/catch_test_macros.hpp>

#include "particles/particles.h"
#include "settings/registry.h"
#include "settings/setting.h"
#include "string_view.h"

using namespace vse;
using namespace vse::particles;

TEST_CASE("Settings: the particle settings are declared and read back", "[particles][settings]")
{
    settings::Registry registry;
    RegisterParticleSettings(&registry);
    const ParticleConfig c = ParticleConfigFromSettings(registry);
    CHECK(c.simulation == SimulationChoice::Auto);
    CHECK(c.enabled);
    CHECK(c.max_particles == 1000000);
    CHECK(c.max_particles_cpu == 100000);
    CHECK(c.max_per_emitter == 100000);
    CHECK(c.quality == ParticleQuality::Medium);
    CHECK(c.steps_per_second == 60);
    CHECK(c.max_steps_per_update == 4);
    CHECK(c.max_replay_steps == 600);
    for (const char* name :
         {"particles.simulation", "particles.enabled", "particles.max_particles", "particles.max_particles_cpu",
          "particles.max_per_emitter", "particles.max_trail_points", "particles.quality", "particles.steps_per_second",
          "particles.max_steps_per_update", "particles.max_replay_steps"})
    {
        CHECK(registry.Find(StringView(name)).IsValid());
    }
}

TEST_CASE("Settings: a registry without the particle settings gives the defaults", "[particles][settings]")
{
    settings::Registry registry;
    const ParticleConfig c = ParticleConfigFromSettings(registry);
    const ParticleConfig defaults;
    CHECK(c.simulation == defaults.simulation);
    CHECK(c.enabled == defaults.enabled);
    CHECK(c.max_particles == defaults.max_particles);
    CHECK(c.max_particles_cpu == defaults.max_particles_cpu);
    CHECK(c.quality == defaults.quality);
    CHECK(c.max_steps_per_update == defaults.max_steps_per_update);
}
