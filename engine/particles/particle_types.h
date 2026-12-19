#pragma once

//! The units, the limits and the handles of the particle module.
//!
//! Lengths are metres, times are seconds, angles are radians, and a colour is linear RGBA with components that may
//! exceed 1 (HDR).

#include "particles/particle_status.h"
#include "types.h"

namespace vse::particles
{

/// The most particles one emitter holds (its ring's capacity).
inline constexpr u32 kMaxEmitterParticles = 1u << 20;

/// The most points of a [[particles::Curve]].
inline constexpr u32 kMaxCurvePoints = 16;

/// The most stops of a [[particles::Gradient]].
inline constexpr u32 kMaxGradientStops = 8;

/// The most bursts of one emitter.
inline constexpr u32 kMaxBursts = 16;

/// The most forces of one emitter.
inline constexpr u32 kMaxForces = 8;

/// The longest lifetime, loop duration or delay a description may name, in seconds.
inline constexpr f32 kMaxSeconds = 3600.0f;

/// The shortest lifetime, loop duration or burst interval a description may name, in seconds: below it a division by
/// the time (the normalised age, the loop phase) loses its meaning.
inline constexpr f32 kMinSeconds = 1.0e-4f;

/// The largest rotation or rotation rate a description may name, in radians (or radians per second).
inline constexpr f32 kMaxRadians = 100000.0f;

/// The largest length, speed or size a description may name, in metres (or metres per second).
inline constexpr f32 kMaxMetres = 100000.0f;

/// A playing emitter in a particle world: its slot and that slot's generation.
///
/// A handle that outlives its emitter is stale, never another emitter's.
///
/// - Thread-safety: thread-compatible plain value.
struct ParticleHandle
{
    u32 index = 0;       ///< The slot in the world's emitter table.
    u32 generation = 0;  ///< The slot's generation; 0 is never one, so a default handle is null.

    /// Returns whether this is not the null handle.
    ///
    /// - Fails: never.
    constexpr bool IsValid() const { return generation != 0; }
    /// Returns whether two handles name the same emitter.
    ///
    /// - Fails: never.
    constexpr bool operator==(const ParticleHandle& other) const
    {
        return index == other.index && generation == other.generation;
    }
    /// Returns whether two handles differ.
    ///
    /// - Fails: never.
    constexpr bool operator!=(const ParticleHandle& other) const { return !(*this == other); }
};

/// The index of an emitter inside a particle asset (a system of emitters); a `kInvalid` value names none.
///
/// - Thread-safety: thread-compatible plain value.
struct EmitterId
{
    /// The value that names no emitter.
    static constexpr u32 kInvalid = 0xFFFFFFFFu;
    u32 value = kInvalid;  ///< The index, or `kInvalid`.

    /// Returns whether this names an emitter.
    ///
    /// - Fails: never.
    constexpr bool IsValid() const { return value != kInvalid; }
};

}  // namespace vse::particles
