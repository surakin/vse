#pragma once

//! How an emitter's particles are drawn beyond their colour curves: a flipbook of frames in the sprite texture, the
//! distance over which a particle fades out against the surface behind it, the quad's alignment and stretch, and a tint
//! with an intensity for emissive effects.

#include "math/vector.h"
#include "particles/particle_status.h"
#include "types.h"

namespace vse::particles
{

/// The most frames a flipbook has along one side.
inline constexpr u32 kMaxFlipbookSide = 16;

/// How the quad of a particle is turned.
enum class ParticleAlignment : u8
{
    Camera = 0,      ///< Faces the camera; the particle's rotation turns it about the view axis.
    Horizontal = 1,  ///< Lies flat in the world's horizontal plane; the rotation turns it about the vertical axis.
    Vertical = 2,    ///< Stands upright and turns about the vertical axis to face the camera; no rotation.
    Velocity = 3,    ///< Its long side runs along the screen projection of the velocity; no rotation.
};

/// A grid of frames in the sprite texture, played over a particle's life.
///
/// - Thread-safety: thread-compatible plain value.
struct FlipbookDesc
{
    u32 columns = 1;     ///< Frames across, 1 to `kMaxFlipbookSide`.
    u32 rows = 1;        ///< Frames down, 1 to `kMaxFlipbookSide`. Frames count row by row from the top left.
    u32 cycles = 1;      ///< How many times the frames play from first to last over the life, 1 to 64.
    bool blend = false;  ///< Whether the picture is a mix of the frame and the next one.
};

/// The look of an emitter's particles.
///
/// - Thread-safety: thread-compatible plain value.
struct LookDesc
{
    FlipbookDesc flipbook;     ///< The frames of the sprite texture.
    f32 soft_distance = 0.0f;  ///< Metres over which a particle fades in from the surface behind it;
                               ///< 0 is a hard edge.
    ParticleAlignment alignment = ParticleAlignment::Camera;  ///< How the quad is turned.
    f32 stretch = 0.0f;        ///< For `Velocity`: the long side grows by this much of the size per metre per second.
    f32 stretch_limit = 4.0f;  ///< For `Velocity`: the longest the long side gets, as a multiple of the size, at
                               ///< least 1.
    Vec3 tint = Vec3(1.0f, 1.0f, 1.0f);  ///< Multiplies the colour after the gradient; each component 0 to 1000.
    f32 intensity = 1.0f;                ///< Multiplies the colour again, 0 to 1000; above 1 is brighter than white;
                                         ///< a tint component times it is at most 60000 (the half-float range).
    f32 trail_tail_width = 0.0f;  ///< For a trail: the ribbon's width at its oldest end as a factor on the width at the
                                  ///< particle, 0 to 1000.
    f32 trail_tail_alpha = 0.0f;  ///< For a trail: the alpha at its oldest end as a factor, 0 to 1.
    bool lit = false;             ///< Whether the particles are lit by the frame's lights (their quads only: a mesh
                                  ///< and a trail are drawn unlit).

    /// Checks every field.
    ///
    /// - Returns: `Ok`, or `InvalidParam` for a value that is not finite or is out of its range.
    /// - Fails: as returned; never aborts and never allocates.
    Status Validate() const;
};

/// The frames a flipbook shows at an age.
///
/// - Thread-safety: thread-compatible plain data.
struct FlipbookFrames
{
    u32 first = 0;   ///< The frame, counted row by row from the top left.
    u32 second = 0;  ///< The next frame (equal to `first` at the end of the last cycle).
    f32 mix = 0.0f;  ///< The weight of `second`, 0 to 1; always 0 when the flipbook does not blend.
};

/// Chooses the frames of a flipbook at a normalised age.
///
/// The age is clamped to 0 to 1; the frame is `floor(t * cycles * frames)` modulo `frames`, and the last frame holds at
/// the end. The shader does the same arithmetic.
///
/// - Param flipbook: a flipbook; a field below 1 counts as 1.
/// - Param t: the normalised age.
/// - Returns: the frames and the weight of the second.
/// - Fails: never.
FlipbookFrames FlipbookAt(const FlipbookDesc& flipbook, f32 t);

}  // namespace vse::particles
