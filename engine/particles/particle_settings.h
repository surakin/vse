#pragma once

//! The particle settings, declared with `settings::Registry` (never read with `getenv`): which simulator runs, the
//! budgets and the quality level.

#include "settings/registry.h"
#include "types.h"

namespace vse::particles
{

/// Which simulator runs the emitters.
enum class SimulationChoice : u8
{
    Auto = 0,  ///< The GPU simulator when the device can and the emitter's features exist there, else the CPU one.
    Gpu = 1,   ///< The GPU simulator; falls back to the CPU one, with a log line, when it cannot run.
    Cpu = 2,   ///< The CPU simulator (the reference).
};

/// How much an effect spends.
enum class ParticleQuality : u8
{
    Low = 0,     ///< Spawn rates are halved.
    Medium = 1,  ///< The rates as authored.
    High = 2,    ///< The rates as authored.
};

/// The values of the particle settings, with the defaults the registry declares.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleConfig
{
    SimulationChoice simulation = SimulationChoice::Auto;  ///< `particles.simulation`.
    bool enabled = true;                                   ///< `particles.enabled`: false plays nothing.
    u32 max_particles = 1000000;     ///< `particles.max_particles`: the live particles of a world on the GPU.
    u32 max_particles_cpu = 100000;  ///< `particles.max_particles_cpu`: the same on the CPU simulator.
    u32 max_per_emitter = 100000;    ///< `particles.max_per_emitter`: the most capacity one emitter may have (the world
                                     ///< enforces it).
    u32 max_trail_points = 1000000;  ///< `particles.max_trail_points`: the trail samples of all emitters of a world
                                     ///< (capacity times points, summed).
    ParticleQuality quality = ParticleQuality::Medium;  ///< `particles.quality`.
    u32 steps_per_second = 60;     ///< `particles.steps_per_second`: the fixed step is its inverse.
    u32 max_steps_per_update = 4;  ///< `particles.max_steps_per_update`: a longer frame drops the rest.
    u32 max_replay_steps = 600;    ///< `particles.max_replay_steps`: the bound of a replay.
};

/// Declares the particle settings, each with an environment variable and a flag.
///
/// - Param registry: the registry to declare them in; not null.
/// - Ownership: borrowed for the call.
/// - Fails: never.
void RegisterParticleSettings(settings::Registry* registry);

/// Reads the particle settings from a registry.
///
/// - Param registry: a registry in which `RegisterParticleSettings` was called; a setting that is missing keeps its
///   default.
/// - Returns: the config.
/// - Fails: never.
ParticleConfig ParticleConfigFromSettings(const settings::Registry& registry);

}  // namespace vse::particles
