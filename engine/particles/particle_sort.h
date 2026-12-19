#pragma once

//! Drawing order of the particles of one emitter: back to front for blended looks, by age, or not at all.

#include "containers/vector.h"
#include "math/vector.h"
#include "particles/particle_buffer.h"
#include "particles/particle_status.h"
#include "types.h"

namespace vse::particles
{

/// How an emitter's particles are ordered for drawing.
enum class SortMode : u8
{
    None = 0,           ///< Spawn order, no work (additive looks do not care).
    Distance = 1,       ///< Farthest from the camera first (alpha blending).
    OldestFirst = 2,    ///< The oldest first: the ring's own order.
    YoungestFirst = 3,  ///< The youngest first: the ring's order reversed.
};

/// The camera the order is taken from.
///
/// - Thread-safety: thread-compatible plain data.
struct SortView
{
    Vec3 eye = Vec3(0.0f, 0.0f, 0.0f);       ///< The camera's position.
    Vec3 forward = Vec3(0.0f, 0.0f, -1.0f);  ///< The direction it looks along (the depth is the distance along it).
};

/// The key a particle's depth sorts by: ascending keys run from the farthest to the nearest.
///
/// A depth that is not finite gets `0xFFFFFFFE` (drawn last); a zero of either sign is one depth. The GPU gives a dead
/// particle `0xFFFFFFFF`, which sorts after that. An integer, so two machines order alike.
///
/// - Param depth: the distance along the view direction.
/// - Fails: never.
u32 SortKeyOfDepth(f32 depth);

/// The depth of a position: `(p - eye) . forward`, summed in the order x, y, z (the GPU computes it the same way).
///
/// - Fails: never.
f32 SortDepth(const SortView& view, f32 x, f32 y, f32 z);

/// Memory the sort reuses between calls, so that a frame allocates nothing once it has grown.
///
/// - Thread-safety: thread-compatible; one sort at a time.
/// - Ownership: owns its arrays.
struct SortScratch
{
    Vector<u32> keys;       ///< Keys of the particles to order.
    Vector<u32> slots;      ///< Their slots.
    Vector<u32> keys_tmp;   ///< The other half of the radix passes.
    Vector<u32> slots_tmp;  ///< The other half of the radix passes.
};

/// Puts the live particles of a buffer in drawing order.
///
/// A stable radix sort on the integer key: particles of equal depth keep their spawn order, so the result is the same
/// on every run and every thread count. Dead and stuck-dead particles are left out.
///
/// - Param buffer: the particles.
/// - Param mode: the order wanted.
/// - Param view: the camera (read for `Distance`).
/// - Param scratch: reusable memory; not null.
/// - Param order: receives the slots in drawing order; not null; replaced.
/// - Returns: `Ok`, or `Budget` when memory is not there (`order` is then empty).
/// - Ownership: `order` and `scratch` are the caller's; the buffer is only read.
/// - Aborts: `scratch` or `order` is null.
/// - Fails: as returned.
Status SortParticles(const ParticleBuffer& buffer, SortMode mode, const SortView& view, SortScratch* scratch,
                     Vector<u32>* order);

}  // namespace vse::particles
