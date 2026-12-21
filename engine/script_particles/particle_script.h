// The particle bindings: scripts play, stop and tune the effects of entities, spawn one-shot effects and hear about
// their particles. This is a separate target above `script` and `particles`, so `script` never includes `particles`;
// the host registers the bindings, the command kinds and the services below with a [[script::ScriptRuntime]]
// (docs/guide/scripting.md, "Effects from scripts").
//
// The frame order is fixed:
//
//  1. the script phase: scripts read the particle state of the tick start and record commands;
//  2. the merge: the commands change the particle components (`ParticleControl`, `ParticleEmitter`) and make the
//     entities of `spawn_at`;
//  3. the transforms, then `particles::ParticleSystem::Update`;
//  4. `EmitParticleEvents`: collisions, deaths and finished effects reach the scripts at the next script phase.
#pragma once

#include "particles/particles.h"
#include "script/bindings.h"
#include "script/merge.h"
#include "script/script_runtime.h"
#include "script/service_slots.h"
#include "string_view.h"
#include "types.h"

namespace vse::script_particles
{

/// The command kinds the particle bindings record (ids the other kinds do not use).
///
/// - Thread-safety: thread-compatible plain data.
enum ParticleCommandKind : u16
{
    kCommandParticlePlay = 150,          ///< `particles.play`.
    kCommandParticleStop = 151,          ///< `particles.stop`.
    kCommandParticleBurst = 152,         ///< `particles.burst`.
    kCommandParticleSpawnAt = 153,       ///< `particles.spawn_at`: makes the entity of a one-shot effect.
    kCommandParticleSetParameter = 154,  ///< `particles.set_parameter`.
};

/// What the particle bindings need: put its address in `MergeServices::extensions[script::kServiceParticles]`.
///
/// - Thread-safety: thread-compatible plain data; `resolve` is called from the script phase's jobs.
/// - Ownership: borrows `user`; it must outlive the runtime.
struct ParticleScriptServices
{
    /// Returns the resource id of the effect called `name`, or 0 for none; thread-safe. Null: `spawn_at` is refused.
    u64 (*resolve)(void* user, StringView name) = nullptr;
    void* user = nullptr;           ///< Passed to `resolve`.
    u32 max_spawns_per_entity = 4;  ///< The most `spawn_at` calls one entity may make in a tick.
};

/// The most particles one `particles.burst` asks for.
inline constexpr u32 kMaxScriptBurst = 10000;

/// Registers the commands that apply the particle writes at the merge (kinds 150 to 154).
///
/// - Param kinds: the runtime's table ([[script::ScriptRuntime::Kinds]]); not null.
/// - Returns: false when an id is taken.
/// - Ownership: borrowed for the call.
/// - Fails: returns false, as described.
bool RegisterParticleCommandKinds(script::CommandKindTable* kinds);

/// Adds the `particles.*` functions: the writes (`play`, `stop`, `burst`, `spawn_at`, `set_parameter`: `world-write`)
/// and the reads (`live_count`, `simulator`: `world-read`, the state of the last update).
///
/// - Param registry: the registry to add to; not null.
/// - Returns: true when all were added.
/// - Ownership: borrowed for the call.
/// - Fails: returns false when a name is taken.
bool RegisterParticleBindings(script::BindingRegistry* registry);

/// The names of the events, for a host that subscribes natively.
inline constexpr const char* kEventParticleCollision = "on_particle_collision";  ///< A particle hit a surface.
inline constexpr const char* kEventParticleDeath = "on_particle_death";          ///< A particle died.
inline constexpr const char* kEventParticleFinished = "on_particle_finished";    ///< A one-shot emitter emptied.

/// What an emit pass did.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleEventReport
{
    u32 emitted = 0;    ///< Events put on the bus.
    u32 unhandled = 0;  ///< Events skipped because the entity has no handler for them.
    u32 throttled = 0;  ///< Events skipped because the entity's partition was at its limit.
};

/// Puts the world's particle events (`ParticleWorld::Events`) on the runtime's event bus, to the entity whose effect
/// raised them, when it listens. The payload is `{position=, velocity=, index=}`, in world coordinates. An effect
/// raises only the events its asset lists (`events` in the source).
///
/// Call it once after `ParticleSystem::Update` and before the next script tick.
///
/// - Param system: tells whose emitter raised an event.
/// - Param world: the particle world whose events are read.
/// - Param runtime: the runtime whose bus receives them.
/// - Param per_partition: the most events one partition is sent in a call.
/// - Returns: the counts.
/// - Thread-safety: thread-compatible; not while a script tick runs.
/// - Ownership: borrows all for the call; nothing is kept.
/// - Fails: never.
ParticleEventReport EmitParticleEvents(const particles::ParticleSystem& system, const particles::ParticleWorld& world,
                                       script::ScriptRuntime* runtime, u32 per_partition = 64);

}  // namespace vse::script_particles
