#pragma once

//! The particle components: what an entity carries to be an emitter. `ParticleSystem` acts on them.

#include "containers/span.h"
#include "math/vector.h"
#include "storage/component_registry.h"
#include "types.h"

namespace vse::particles
{

/// The stable ids of the particle components.
enum ParticleComponentId : u32
{
    kParticleEmitterId = 150,  ///< `ParticleEmitter`: stored.
    kParticleControlId = 151,  ///< `ParticleControl`: stored, cleared by the system.
    kParticleStateId = 152,    ///< `ParticleState`: derived by `ParticleSystem`.
    kParticleBoundsId = 153,   ///< `ParticleBounds`: derived by `ParticleSystem`.
};

/// When an emitter that was stopped by the entity's end goes away.
enum class ParticleStopMode : u8
{
    Kill = 0,   ///< At once.
    Drain = 1,  ///< It stops spawning and goes when its last particle has.
};

/// What an emitter does while the camera does not see it.
enum class ParticleOffscreen : u8
{
    Auto = 0,   ///< `Sleep` for an effect with a looping emitter, `Keep` for a one-shot.
    Keep = 1,   ///< Runs on.
    Sleep = 2,  ///< Freezes; on waking it catches up, up to a bound.
    Kill = 3,   ///< Goes after `kill_delay` seconds out of sight.
};

/// An effect played at the entity's `ecs::WorldTransform`: every emitter of the effect, at its offset.
///
/// The entity's rotation turns the offsets, not the shapes or directions of the emitters.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleEmitter
{
    u64 asset = 0;                                          ///< The resource id of the effect (0 for none).
    u32 seed = 0;                                           ///< 0 keeps the effect's seeds; else added to them.
    u8 priority = 0;                                        ///< Higher keeps spawning when the world's budget runs out.
    bool play_on_start = true;                              ///< Whether it spawns when first seen.
    ParticleStopMode stop_mode = ParticleStopMode::Drain;   ///< What the entity's end does.
    ParticleOffscreen offscreen = ParticleOffscreen::Auto;  ///< What being out of sight does.
    f32 scale = 1.0f;               ///< On the offsets, the shape, the speeds and the sizes; 0.01 to 100.
    f32 time_scale = 1.0f;          ///< 0 to 100.
    f32 kill_delay = 2.0f;          ///< For `ParticleOffscreen::Kill`, seconds, 0 or more.
    f32 lod_near = 30.0f;           ///< The full spawn rate up to this distance from the camera.
    f32 lod_far = 80.0f;            ///< `lod_rate` from this distance on; between, a straight line.
    f32 lod_rate = 0.25f;           ///< The rate factor far away, 0 to 1.
    f32 cull_distance = 200.0f;     ///< Beyond it the emitter counts as out of sight.
    bool remove_when_done = false;  ///< The system plays the effect once and then destroys the entity.
    bool playing = true;            ///< Written by the system: whether it spawns (saved).
    f32 age = 0.0f;                 ///< Written by the system: how long it has played, seconds (saved).
};

/// The commands of `ParticleControl`.
enum class ParticleCommand : u8
{
    None = 0,   ///< Nothing.
    Play = 1,   ///< Spawn.
    Stop = 2,   ///< Stop spawning; the particles live out.
    Burst = 3,  ///< Spawn `count` particles at once from every emitter of the effect.
};

/// A one-shot command; the system runs it and sets it back to `None`.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleControl
{
    ParticleCommand command = ParticleCommand::None;  ///< The command.
    u32 count = 0;                                    ///< For `Burst`.
};

/// What became of an emitter entity.
enum class ParticleEntityStatus : u8
{
    Playing = 0,   ///< Its emitters run.
    Sleeping = 1,  ///< Out of sight and frozen.
    NoAsset = 2,   ///< No effect, or it could not be loaded.
    Refused = 3,   ///< The world's budgets or a bad value refused it.
    Ended = 4,     ///< Killed out of sight.
};

/// What an emitter entity is doing.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleState
{
    u32 live = 0;                                                 ///< The particles of its emitters.
    u32 gpu_emitters = 0;                                         ///< Of its emitters, those on the GPU.
    ParticleEntityStatus status = ParticleEntityStatus::NoAsset;  ///< The state.
};

/// The box its particles stay in, around the entity, in the world's axes.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleBounds
{
    Vec3 min;  ///< The lowest corner, relative to the entity.
    Vec3 max;  ///< The highest corner, relative to the entity.
};

/// Registers the four components with a registry (for storage and scripts).
///
/// - Param registry: the registry; not null.
/// - Returns: false when one was refused (registered already, or an id taken).
/// - Ownership: borrowed for the call.
/// - Fails: as returned.
bool RegisterParticleComponents(storage::ComponentRegistry* registry);

/// The parameters of an effect a game or a host sets by number, in the order of their names: scale, time_scale,
/// kill_delay, lod_near, lod_far, lod_rate, cull_distance.
inline constexpr u32 kParticleParameterCount = 7;

/// Returns the name of a parameter, or null past the last.
///
/// - Param parameter: below `kParticleParameterCount`.
/// - Ownership: a static string.
/// - Fails: null for another number.
const char* ParticleParameterName(u32 parameter);

/// Sets a parameter of an emitter component.
///
/// - Param emitter: the component to write; not null.
/// - Param parameter: below `kParticleParameterCount`.
/// - Param value: within the parameter's range (scale 0.01 to 100, time_scale 0 to 100, kill_delay 0 to 3600, lod_near,
///   lod_far and cull_distance 0 to 100000, lod_rate 0 to 1).
/// - Returns: false, with nothing written, for another parameter or a value outside the range (NaN too).
/// - Ownership: borrowed for the call.
/// - Fails: as returned.
bool SetParticleParameter(ParticleEmitter* emitter, u32 parameter, f64 value);

/// Adds a command to a control, as the commands of one tick merge: bursts add up beside a play or a stop, and of those
/// the last one stands.
///
/// - Param control: the control to merge into; not null.
/// - Param command: the command.
/// - Param count: for `Burst`, the particles; the sum stops at `limit`.
/// - Param limit: the most one control asks for.
/// - Ownership: borrowed for the call.
/// - Fails: never.
void AddParticleCommand(ParticleControl* control, ParticleCommand command, u32 count, u32 limit);

}  // namespace vse::particles
