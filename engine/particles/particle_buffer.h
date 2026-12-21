#pragma once

//! The storage of one emitter's particles on the CPU: a fixed-capacity ring in structure-of-arrays form.
//!
//! It is allocated once from the emitter's capacity and never grows: stepping allocates nothing. The live window is
//! `[first, first + count)` modulo the capacity, in spawn order (the oldest at the front).

#include "containers/vector.h"
#include "particles/emitter_desc.h"
#include "particles/particle_types.h"
#include "types.h"

namespace vse::particles
{

/// The bits of a particle's flags byte.
enum ParticleFlag : u8
{
    kParticleDead = 1,   ///< The particle's age reached its lifetime; it stays in the window until the oldest ones
                         ///< retire.
    kParticleStuck = 2,  ///< The particle stuck to what it hit: it ages but no longer moves or feels forces.
};

/// One emitter's particles: a ring of fixed capacity, a field per array.
///
/// A slot is a position in the arrays; the particle `i` places from the front is in slot `(first + i) % capacity`.
///
/// - Thread-safety: thread-compatible; one thread steps a buffer at a time, and reads of a buffer nobody steps may
///   run on many threads.
/// - Ownership: owns its arrays; movable, not copyable.
struct ParticleBuffer
{
    Vector<f32> position_x;        ///< Position, metres.
    Vector<f32> position_y;        ///< Position, metres.
    Vector<f32> position_z;        ///< Position, metres.
    Vector<f32> velocity_x;        ///< The base velocity in metres per second (before the speed curve).
    Vector<f32> velocity_y;        ///< The base velocity in metres per second.
    Vector<f32> velocity_z;        ///< The base velocity in metres per second.
    Vector<f32> age;               ///< Seconds since birth.
    Vector<f32> lifetime;          ///< Seconds the particle lives.
    Vector<f32> inv_lifetime;      ///< `1 / lifetime`, computed once at birth.
    Vector<f32> size;              ///< The size at birth, metres; the size curve is a factor on it.
    Vector<f32> rotation;          ///< Radians.
    Vector<f32> angular_velocity;  ///< Radians per second.
    Vector<f32> colour_r;          ///< The start colour; the gradient is a factor on it.
    Vector<f32> colour_g;          ///< The start colour.
    Vector<f32> colour_b;          ///< The start colour.
    Vector<f32> colour_a;          ///< The start alpha.
    Vector<u32> spawn_index;       ///< The index the particle was born with (the key of its random draws).
    Vector<u8> flags;              ///< `ParticleFlag` bits.
    Vector<u32> ticks;             ///< With a trail: the steps each particle has run since birth.
    Vector<f32> trail_x;           ///< With a trail: the sampled positions; sample `k` of slot `s` is at
                                   ///< `(k % trail_points) * capacity + s`.
    Vector<f32> trail_y;           ///< The sampled positions.
    Vector<f32> trail_z;           ///< The sampled positions.
    u32 trail_points = 0;          ///< Samples per particle; 0 for no trail.
    u32 trail_stride = 0;          ///< Steps between two samples; set by the step.
    u32 capacity = 0;              ///< The ring's size.
    u32 first = 0;                 ///< The slot of the oldest particle of the window.
    u32 count = 0;                 ///< How many slots the window holds, dead ones included.

    /// Allocates a buffer of `capacity` slots, all empty.
    ///
    /// - Param capacity: 1 to `kMaxEmitterParticles`.
    /// - Param out: the buffer to fill; not null; replaced.
    /// - Param trail_points: the samples each particle's trail keeps, 0 to `kMaxTrailPoints`.
    /// - Returns: `Ok`, `InvalidParam` for a capacity or a sample count out of range, or `Budget` when the memory is
    /// not there; `out`
    ///   is empty on a failure.
    /// - Ownership: `out` takes the arrays; nothing is borrowed after the call.
    /// - Aborts: `out` is null.
    /// - Fails: as returned.
    static Status Create(u32 capacity, ParticleBuffer* out, u32 trail_points = 0);

    /// Returns the slot of the particle `i` places from the front of the window.
    ///
    /// - Param i: below `count`.
    /// - Fails: never.
    u32 Slot(u32 i) const
    {
        const u32 s = first + i;
        return s >= capacity ? s - capacity : s;
    }

    /// Returns how many particles of the window are alive (not dead).
    ///
    /// - Fails: never.
    u32 LiveCount() const;
};

}  // namespace vse::particles
