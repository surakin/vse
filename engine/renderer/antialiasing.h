#pragma once

//! The anti-aliasing methods of the frame and the size the scene is drawn at.

#include "math/vector.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// How the frame's edges are smoothed; the values of the `antialiasing` render setting, in its order.
///
/// - Thread-safety: immutable.
enum class AntiAliasing : u8
{
    Off,     ///< Nothing.
    Smaa,    ///< Subpixel morphological filtering of the finished picture.
    Taa,     ///< The jittered frames are blended over time.
    Msaa2x,  ///< Multisampling, 2 samples a pixel.
    Msaa4x,  ///< Multisampling, 4 samples.
    Msaa8x,  ///< Multisampling, 8 samples.
};

/// Returns the samples per pixel the scene's geometry is drawn with.
///
/// - Param method: a method.
/// - Returns: 2, 4 or 8 for multisampling, else 1.
/// - Fails: never.
constexpr u32 SamplesOf(AntiAliasing method)
{
    switch (method)
    {
    case AntiAliasing::Msaa2x: return 2;
    case AntiAliasing::Msaa4x: return 4;
    case AntiAliasing::Msaa8x: return 8;
    case AntiAliasing::Off:
    case AntiAliasing::Smaa:
    case AntiAliasing::Taa: break;
    }
    return 1;
}

/// The sub-pixel offset the temporal filter draws a frame with: a Halton (2, 3) sequence of 8.
///
/// - Param index: frames since the view's history was reset.
/// - Returns: x and y in pixels, each in [-0.5, 0.5]; the same again every 8 frames.
/// - Fails: never.
Vec2 TemporalJitter(u32 index);
/// Returns one side of the size the scene is drawn at for an output side and a render scale.
///
/// - Param output: the output's width or height.
/// - Param scale: the `render_scale` setting.
/// - Param limit: the device's largest texture side.
/// - Returns: `output * scale` rounded, at least 1 and at most `limit`.
/// - Fails: never.
u32 ScaledExtent(u32 output, f32 scale, u32 limit);

/// Returns whether the shaders of the filters and of multisampling are minted in a format: SPIR-V, DXIL and Metal
/// libraries all are.
///
/// - Param format: the device's shader format.
/// - Returns: true for every format a device reports.
/// - Fails: never.
constexpr bool HasAntiAliasingShaders(rhi::ShaderFormat format)
{
    return format == rhi::ShaderFormat::Spirv || format == rhi::ShaderFormat::Dxil ||
           format == rhi::ShaderFormat::MetalLib;
}

/// Returns the method that will run when one is asked for.
///
/// - Param requested: the setting's value.
/// - Param caps: the device's capabilities.
/// - Returns: `requested`, or `Off` for a method this device or this build does not run.
/// - Fails: never.
AntiAliasing ResolveAntiAliasing(AntiAliasing requested, const rhi::DeviceCaps& caps);

}  // namespace vse::renderer
