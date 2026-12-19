#pragma once

//! The forces of an emitter and the noise field behind the curl force.
//!
//! A force changes a particle's velocity once per step. All of it is `+ - * /` and `Sqrt` on `f32`, written so the
//! shader of the GPU simulator can repeat it operation for operation.

#include "math/vector.h"
#include "particles/emitter_desc.h"
#include "particles/particle_buffer.h"
#include "types.h"

namespace vse::particles
{

/// Value noise on the integer lattice: the lattice values are the `Random` hash of the lattice point, blended with the
/// smoothstep.
///
/// - Param seed: the field's seed.
/// - Param field: which of the three potential fields (any number; different numbers give independent fields).
/// - Param x: the position in lattice units; finite (a non-finite or huge value counts as 0).
/// - Param y: as `x`.
/// - Param z: as `x`.
/// - Returns: a number in `[-1, 1]`.
/// - Fails: never.
f32 ValueNoise(u32 seed, u32 field, f32 x, f32 y, f32 z);

/// The curl of a vector potential made of three value-noise fields, by central differences: a divergence-free field,
/// so the particles swirl without gathering.
///
/// - Param seed: the field's seed.
/// - Param x: the position in lattice units.
/// - Param y: as `x`.
/// - Param z: as `x`.
/// - Returns: the field there; each component is within `+-6`.
/// - Fails: never.
Vec3 CurlNoise(u32 seed, f32 x, f32 y, f32 z);

/// Applies one force to the live particles of a range of slots: `velocity += ...` for each.
///
/// Dead particles are skipped. The kind is decided once per call, not once per particle.
///
/// - Param force: the force; valid (`EmitterDesc::Validate`).
/// - Param seed: the emitter's seed (the noise field's).
/// - Param dt: the step in seconds.
/// - Param time: the emitter's time in seconds (for gusts and scrolling noise).
/// - Param origin_offset: added to the force's centre: where the emitter is, for particles in world space, else zero.
/// - Param buffer: the particles; written.
/// - Param from: the first slot.
/// - Param to: one past the last slot; not above the capacity.
/// - Ownership: borrowed for the call.
/// - Aborts: `to` is above the buffer's capacity.
/// - Fails: never.
void ApplyForce(const ForceDesc& force, u32 seed, f32 dt, f32 time, ParticleBuffer* buffer, u32 from, u32 to,
                Vec3 origin_offset);

}  // namespace vse::particles
