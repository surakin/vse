#include "particles/particle_settings.h"

#include "settings/setting.h"
#include "string_view.h"

namespace vse::particles
{

namespace
{

const char* const kSimulationNames[] = {"auto", "gpu", "cpu"};
const char* const kQualityNames[] = {"low", "medium", "high"};

void Declare(settings::Registry* registry, settings::SettingDesc desc, const char* env, const char* flag,
             const char* label, const char* description, bool advanced)
{
    desc.env = env;
    desc.flag = flag;
    desc.label = label;
    desc.description = description;
    desc.group = "particles";
    if (advanced)
    {
        desc.flags = settings::kAdvanced;
    }
    registry->Register(desc);
}

i64 Int(const settings::Registry& r, const char* key)
{
    return settings::Setting<i64>::Find(r, StringView(key)).Get();
}

}  // namespace

void RegisterParticleSettings(settings::Registry* registry)
{
    Declare(registry, settings::MakeEnum("particles.simulation", kSimulationNames, 3, 0), "ENGINE_PARTICLES_SIMULATION",
            "particles-simulation", "Particle simulator",
            "which simulator runs the effects: auto (the GPU when it can), gpu or cpu", false);
    Declare(registry, settings::MakeBool("particles.enabled", true), "ENGINE_PARTICLES_ENABLED", "particles-enabled",
            "Particles", "whether effects play at all", false);
    Declare(registry, settings::MakeInt("particles.max_particles", 1000000, 1, 100000000), "ENGINE_PARTICLES_MAX",
            "particles-max", "Particle budget (GPU)", "the most live particles of a world on the GPU simulator", false);
    Declare(registry, settings::MakeInt("particles.max_particles_cpu", 100000, 1, 100000000),
            "ENGINE_PARTICLES_MAX_CPU", "particles-max-cpu", "Particle budget (CPU)",
            "the most live particles of a world on the CPU simulator", false);
    Declare(
        registry, settings::MakeInt("particles.max_per_emitter", 100000, 1, 1048576),
        "ENGINE_PARTICLES_MAX_PER_EMITTER", "particles-max-per-emitter", "Particles per emitter",
        "the most capacity one emitter may have; the particle world refuses a larger one when it creates the emitter",
        true);
    Declare(registry, settings::MakeInt("particles.max_trail_points", 1000000, 0, 33554432),
            "ENGINE_PARTICLES_MAX_TRAIL_POINTS", "particles-max-trail-points", "Particle trail budget",
            "the most remembered trail positions of all emitters of a world (capacity times points of each)", true);
    Declare(registry, settings::MakeEnum("particles.quality", kQualityNames, 3, 1), "ENGINE_PARTICLES_QUALITY",
            "particles-quality", "Particle quality",
            "low halves the spawn rates; medium and high play them as authored", false);
    Declare(registry, settings::MakeInt("particles.steps_per_second", 60, 10, 240), "ENGINE_PARTICLES_STEPS_PER_SECOND",
            "particles-steps-per-second", "Particle steps per second", "the fixed step of the simulation", true);
    Declare(registry, settings::MakeInt("particles.max_steps_per_update", 4, 1, 64), "ENGINE_PARTICLES_MAX_STEPS",
            "particles-max-steps", "Particle steps per frame",
            "the most fixed steps one frame runs; a longer frame drops the rest so a hitch cannot spiral", true);
    Declare(registry, settings::MakeInt("particles.max_replay_steps", 600, 1, 100000), "ENGINE_PARTICLES_MAX_REPLAY",
            "particles-max-replay", "Particle replay bound",
            "the most steps run to rebuild an emitter after a reset or a switch of simulator", true);
}

ParticleConfig ParticleConfigFromSettings(const settings::Registry& registry)
{
    ParticleConfig c;
    if (registry.Find(StringView("particles.simulation")).IsValid())
    {
        c.simulation = settings::Setting<SimulationChoice>::Find(registry, StringView("particles.simulation")).Get();
    }
    if (registry.Find(StringView("particles.enabled")).IsValid())
    {
        c.enabled = settings::Setting<bool>::Find(registry, StringView("particles.enabled")).Get();
    }
    if (registry.Find(StringView("particles.max_particles")).IsValid())
    {
        c.max_particles = static_cast<u32>(Int(registry, "particles.max_particles"));
        c.max_particles_cpu = static_cast<u32>(Int(registry, "particles.max_particles_cpu"));
        c.max_per_emitter = static_cast<u32>(Int(registry, "particles.max_per_emitter"));
        c.max_trail_points = static_cast<u32>(Int(registry, "particles.max_trail_points"));
        c.steps_per_second = static_cast<u32>(Int(registry, "particles.steps_per_second"));
        c.max_steps_per_update = static_cast<u32>(Int(registry, "particles.max_steps_per_update"));
        c.max_replay_steps = static_cast<u32>(Int(registry, "particles.max_replay_steps"));
    }
    if (registry.Find(StringView("particles.quality")).IsValid())
    {
        c.quality = settings::Setting<ParticleQuality>::Find(registry, StringView("particles.quality")).Get();
    }
    return c;
}

}  // namespace vse::particles
