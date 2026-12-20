#pragma once

//! The curves and the gradient that decide how a particle looks at its age, in the layout the draw shader reads.

#include "particles/emitter_desc.h"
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
};

static_assert(sizeof(GpuLookGradient) == 4 * (1 + 8 * 5), "the shader's gradient is 41 words");
static_assert(sizeof(GpuLookParams) == 3 * 132 + 164, "the shader's look block");

/// Copies the look curves of a description into the shader's layout.
///
/// - Param desc: a description that passes `Validate`.
/// - Param out: receives the block; not null.
/// - Ownership: `out` is the caller's; the description is only read.
/// - Aborts: `out` is null.
/// - Fails: never.
void MakeGpuLookParams(const particles::EmitterDesc& desc, GpuLookParams* out);

}  // namespace vse::particles_render
