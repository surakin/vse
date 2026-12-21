#pragma once

//! What particles raise (birth, death, collision, the end of an effect) and the links by which one emitter's events
//! spawn another's particles.

#include "math/vector.h"
#include "particles/emitter_desc.h"
#include "types.h"

namespace vse::particles
{

/// The kind of a particle event.
enum class ParticleEventKind : u8
{
    Birth = 0,  ///< A particle was born.
    Death,      ///< A particle died: of age or on a surface.
    Collision,  ///< A particle touched a surface (`velocity` is the one it arrived with).
    Finished,   ///< A one-shot emitter has spawned all it will and its last particle is gone.
};

/// The bit of `kind` in an event mask.
///
/// - Fails: never.
constexpr u8 ParticleEventBit(ParticleEventKind kind)
{
    return static_cast<u8>(1u << static_cast<u32>(kind));
}

inline constexpr u8 kAllParticleEvents = 0x0F;  ///< Every kind.

/// The most events of one update kept for delivery; the oldest beyond it are dropped and counted.
inline constexpr u32 kMaxWorldEvents = 4096;

inline constexpr u32 kMaxSubEmitterLinks = 2;        ///< The most links out of one emitter.
inline constexpr u32 kMaxSubEmitterDepth = 3;        ///< The most emitters in one chain of links, the first included.
inline constexpr u32 kMaxSubEmitterCount = 64;       ///< The most particles one event spawns.
inline constexpr f32 kMaxSubEmitterInherit = 10.0f;  ///< The largest factor on the inherited velocity.

/// "When a particle of this emitter raises `kind`, spawn `count` particles of another at that point."
///
/// - Thread-safety: thread-compatible plain data.
struct SubEmitterLink
{
    ParticleEventKind kind = ParticleEventKind::Death;  ///< `Death` or `Collision`.
    u32 emitter = 0;                                    ///< The child: its index in the effect.
    u32 count = 1;                                      ///< Particles per event, 1 to `kMaxSubEmitterCount`.
    f32 probability = 1.0f;                             ///< The chance of each particle, 0 to 1.
    f32 inherit = 0.0f;                                 ///< The part of the parent particle's velocity added.
    bool inherit_colour = false;                        ///< Takes the parent particle's colour.

    /// Checks the values, not the child's index.
    ///
    /// - Returns: whether the link is within its limits.
    /// - Fails: never.
    bool Valid() const
    {
        return (kind == ParticleEventKind::Death || kind == ParticleEventKind::Collision) && count >= 1 &&
               count <= kMaxSubEmitterCount && probability >= 0.0f && probability <= 1.0f &&
               inherit >= -kMaxSubEmitterInherit && inherit <= kMaxSubEmitterInherit;
    }
};

/// One event as a step of an emitter notes it, in the emitter's own space.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleStepEvent
{
    ParticleEventKind kind = ParticleEventKind::Birth;  ///< What happened.
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);             ///< Where.
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);             ///< The particle's velocity then.
    ParticleColour colour;                              ///< The particle's start colour.
    u32 spawn_index = 0;                                ///< The index it was born with.
};

/// A spawn an event asks of a child emitter, in the child's space.
///
/// - Thread-safety: thread-compatible plain data.
struct SpawnTrigger
{
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);  ///< The point the particles start around.
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);  ///< Added to their velocity (the inherited part, already scaled).
    ParticleColour colour;                   ///< Their colour, when `use_colour`.
    bool use_colour = false;                 ///< Whether `colour` replaces the child's own.
    u32 count = 1;                           ///< How many.
    f32 probability = 1.0f;                  ///< The chance of each.
};

}  // namespace vse::particles
