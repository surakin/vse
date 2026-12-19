#pragma once

//! The emitter description in the layout the particle compute shader reads.

#include "particles/emitter_desc.h"
#include "particles/particle_status.h"
#include "types.h"

namespace vse::particles_render
{

/// One curve of the shader's table: the points of a `particles::Curve`.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuSimCurve
{
    u32 count = 0;       ///< How many points are set; 0 means the constant 1.
    f32 t[16] = {};      ///< The normalised ages.
    f32 value[16] = {};  ///< The values.
};

/// One force of the shader's table: the fields of a `particles::ForceDesc`, the kind as a number.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuSimForce
{
    u32 kind = 0;          ///< `particles::ForceKind` as a number.
    f32 vector[3] = {};    ///< The direction, acceleration or velocity.
    f32 origin[3] = {};    ///< The centre, relative to the emitter.
    f32 strength = 0.0f;   ///< The size of the effect.
    f32 quadratic = 0.0f;  ///< The drag's coefficient on the speed.
    f32 radius = 1.0f;     ///< The distance of the fall-off.
    f32 rate = 0.0f;       ///< The vortex's coupling or the wind's gust size.
    f32 frequency = 1.0f;  ///< The noise's or the gust's frequency.
};

/// What the shader needs of an emitter's description, in plain 32-bit words (no vector types, so the layout is the same
/// in C++ and in the shader's storage buffer).
///
/// - Thread-safety: thread-compatible plain data.
struct GpuSimParams
{
    u32 seed = 0;                 ///< The emitter's seed.
    u32 world_space = 1;          ///< 1 for a world-space emitter, 0 for a local one.
    u32 shape_kind = 0;           ///< `particles::ShapeKind` as a number.
    u32 surface_only = 0;         ///< Whether particles start on the shape's surface.
    f32 life_min = 1.0f;          ///< The lifetime range.
    f32 life_max = 1.0f;          ///< The lifetime range.
    f32 speed_min = 1.0f;         ///< The initial speed range.
    f32 speed_max = 1.0f;         ///< The initial speed range.
    f32 size_min = 0.1f;          ///< The initial size range.
    f32 size_max = 0.1f;          ///< The initial size range.
    f32 rotation_min = 0.0f;      ///< The start rotation range.
    f32 rotation_max = 0.0f;      ///< The start rotation range.
    f32 spin_min = 0.0f;          ///< The rotation rate range.
    f32 spin_max = 0.0f;          ///< The rotation rate range.
    f32 colour_min[4] = {};       ///< The low end of the start colour (r, g, b, a).
    f32 colour_max[4] = {};       ///< The high end of the start colour.
    f32 extent[3] = {};           ///< The half sizes of a box (the half length of an edge in x).
    f32 radius = 0.5f;            ///< The radius of a sphere, hemisphere, disc or cone.
    f32 angle = 0.0f;             ///< The half angle of a cone.
    f32 arc = 0.0f;               ///< The arc of a disc.
    f32 spread = 0.0f;            ///< The random deviation of the direction.
    f32 inherit_velocity = 0.0f;  ///< The share of the emitter's velocity a birth takes.
    u32 force_count = 0;          ///< How many forces are set.
    GpuSimForce forces[8];        ///< The forces, in order.
    GpuSimCurve speed_curve;      ///< The factor on the velocity over the normalised age.
    GpuSimCurve rotation_curve;   ///< The factor on the rotation rate over the normalised age.
};

static_assert(sizeof(GpuSimForce) == 48, "the shader's force is twelve words");
static_assert(sizeof(GpuSimCurve) == 132, "the shader's curve is 33 words");
static_assert(sizeof(GpuSimParams) == 4 * (4 + 10 + 8 + 3 + 3 + 2 + 1) + 8 * 48 + 2 * 132,
              "the shader's parameter block");

/// Fills the shader's parameters from a description.
///
/// A mesh-surface shape and any collision are not simulated on the GPU yet: the emitter stays on the CPU.
///
/// - Param desc: a description that passed `Validate`.
/// - Param out: receives the parameters; not null.
/// - Returns: `Ok`, `InvalidParam` for a description that fails `Validate`, or `Unsupported` for a surface shape or a
///   collision mode.
/// - Ownership: `out` is the caller's.
/// - Aborts: `out` is null.
/// - Fails: as returned; `out` is left empty.
particles::Status MakeGpuSimParams(const particles::EmitterDesc& desc, GpuSimParams* out);

}  // namespace vse::particles_render
