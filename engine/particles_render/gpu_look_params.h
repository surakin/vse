#pragma once

//! The curves and the gradient that decide how a particle looks at its age, in the layout the draw shader reads.

#include "particles/emitter_desc.h"
#include "particles/particle_look.h"
#include "particles_render/gpu_sim_params.h"
#include "types.h"

namespace vse::particles_render
{

/// The gradient of the colour over the normalised age, as the draw shader reads it.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuLookGradient
{
    u32 count = 0;  ///< How many stops are set; 0 means white.
    f32 t[8] = {};  ///< The normalised ages.
    f32 r[8] = {};  ///< Red at each stop.
    f32 g[8] = {};  ///< Green at each stop.
    f32 b[8] = {};  ///< Blue at each stop.
    f32 a[8] = {};  ///< Alpha at each stop.
};

/// How the quad is drawn: the flipbook, the soft fade, the alignment and the tint, as the draw shader reads them.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuLookStyle
{
    u32 columns = 1;                     ///< Flipbook frames across.
    u32 rows = 1;                        ///< Flipbook frames down.
    u32 cycles = 1;                      ///< Plays of the frames over the life.
    u32 blend = 0;                       ///< 1 to mix a frame with the next.
    f32 soft_distance = 0.0f;            ///< Metres of fade against the surface behind; 0 is hard.
    u32 alignment = 0;                   ///< `particles::ParticleAlignment`.
    f32 stretch = 0.0f;                  ///< Growth of the long side per metre per second, in sizes.
    f32 stretch_limit = 4.0f;            ///< The longest the long side gets, in sizes.
    f32 tint[3] = {1.0f, 1.0f, 1.0f};    ///< Multiplies the colour.
    f32 intensity = 1.0f;                ///< Multiplies it again.
    u32 trail_points = 0;                ///< Trail samples per particle, 0 for no trail (set by the pass).
    u32 trail_stride = 1;                ///< Steps between two samples (set by the pass).
    f32 trail_tail_width = 0.0f;         ///< The ribbon's width at its oldest end, as a factor.
    f32 trail_tail_alpha = 0.0f;         ///< The alpha at its oldest end, as a factor.
    f32 origin[3] = {0.0f, 0.0f, 0.0f};  ///< Added to every position (a local-space emitter's place; set by the pass).
    f32 origin_pad = 0.0f;               ///< Pads the block to the shader's layout.
};

/// What the draw shader needs of an emitter's description: the factors on the size, its aspect, the alpha and the
/// colour gradient.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuLookParams
{
    GpuSimCurve size;        ///< The factor on the size over the normalised age.
    GpuSimCurve size_y;      ///< The further factor on the height.
    GpuSimCurve alpha;       ///< The factor on the alpha.
    GpuLookGradient colour;  ///< The factor on the colour.
    GpuLookStyle style;      ///< The quad: frames, soft fade, alignment, tint.
};

static_assert(sizeof(GpuLookGradient) == 4 * (1 + 8 * 5), "the shader's gradient is 41 words");
static_assert(sizeof(GpuLookStyle) == 80, "the shader's style is twenty words");
static_assert(sizeof(GpuLookParams) == 3 * 132 + 164 + 80, "the shader's look block");

/// Copies the look curves of a description and the look into the shader's layout.
///
/// - Param desc: a description that passes `Validate`.
/// - Param look: a look that passes `Validate`.
/// - Param out: receives the block; not null.
/// - Ownership: `out` is the caller's; the description is only read.
/// - Aborts: `out` is null.
/// - Fails: never.
void MakeGpuLookParams(const particles::EmitterDesc& desc, const particles::LookDesc& look, GpuLookParams* out);

}  // namespace vse::particles_render
