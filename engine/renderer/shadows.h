#pragma once

//! What the `shadows` render setting asks for and what a device can give: the presets' map sizes, cascades and filter.

#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// How good shadows are; the values of the `shadows` render setting, in its order.
///
/// - Thread-safety: immutable.
enum class ShadowQuality : u8
{
    Off,     ///< No light casts a shadow.
    Low,     ///< Two sun cascades, small tiles, one comparison a pixel.
    Medium,  ///< Three sun cascades and a 3 x 3 filter.
    High,    ///< Four sun cascades, large tiles and a 5 x 5 filter.
};

/// The most sun cascades a preset has.
inline constexpr u32 kMaxShadowCascades = 4;
/// The smallest side of a spot or point light's tile, in texels.
inline constexpr u32 kMinShadowTile = 128;

/// The sizes and constants of one shadow quality. All sizes are texels and powers of two.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowPreset
{
    /// Tiles the sun's distance is split into; 0 when shadows are off.
    u32 cascade_count = 0;
    /// The side of one cascade's tile.
    u32 cascade_size = 0;
    /// The side of the square texture the spot and point lights' tiles share.
    u32 atlas_size = 0;
    /// The largest side of one spot light's, or one point light face's, tile.
    u32 max_tile_size = 0;
    /// The width of the filter in texels: 1 (bilinear), 3 or 5 (tents).
    u32 filter_width = 0;
    /// How far along its normal a lit point is moved before it is compared, in texels of the map.
    f32 normal_offset = 0.0f;
    /// The depth pass's constant bias ([[rhi::GraphicsPipelineDesc::depth_bias]]).
    i32 depth_bias = 0;
    /// The depth pass's slope bias ([[rhi::GraphicsPipelineDesc::depth_bias_slope]]).
    f32 depth_bias_slope = 0.0f;
};

/// What [[renderer::ResolveShadows]] decided.
///
/// - Thread-safety: thread-compatible plain data.
struct ResolvedShadows
{
    /// The quality that runs: the requested one, or `Off`.
    ShadowQuality quality = ShadowQuality::Off;
    /// Its sizes, made smaller where the device's largest texture demands it.
    ShadowPreset preset;
    /// Whether a size of `preset` is below the quality's own.
    bool reduced = false;
};

/// Returns the sizes and constants of a quality, before a device's limits.
///
/// - Param quality: a quality.
/// - Returns: its preset; all zero for `Off`.
/// - Fails: never.
ShadowPreset ShadowPresetOf(ShadowQuality quality);

/// Returns the size of the sun's map, which holds a preset's cascades side by side: one row of two tiles, or two rows.
///
/// - Param preset: a preset.
/// - Param width: receives the width in texels; 0 without cascades. Must not be null.
/// - Param height: receives the height in texels. Must not be null.
/// - Ownership: `width` and `height` are borrowed for the call.
/// - Fails: never.
void SunMapExtent(const ShadowPreset& preset, u32* width, u32* height);

/// Returns whether the shadow shaders are minted in a format: SPIR-V only.
///
/// - Param format: the device's shader format.
/// - Returns: true for a format that has them.
/// - Fails: never.
constexpr bool HasShadowShaders(rhi::ShaderFormat format)
{
    return format == rhi::ShaderFormat::Spirv;
}

/// Returns the shadows that will run when a quality is asked for.
///
/// - Param requested: the setting's value.
/// - Param caps: the device's capabilities.
/// - Returns: the quality and its sizes, halved until each map fits the device's largest texture; `Off` when the device
/// has no shadow shaders, no depth format, or no room for a map of eight of the smallest tiles a side.
/// - Fails: never.
ResolvedShadows ResolveShadows(ShadowQuality requested, const rhi::DeviceCaps& caps);

}  // namespace vse::renderer
