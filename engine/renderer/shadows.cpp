#include "renderer/shadows.h"

#include "algorithm.h"

namespace vse::renderer
{

ShadowPreset ShadowPresetOf(ShadowQuality quality)
{
    ShadowPreset p;
    switch (quality)
    {
    case ShadowQuality::Off: return p;
    case ShadowQuality::Low:
        p.cascade_count = 2;
        p.cascade_size = 1024;
        p.atlas_size = 2048;
        p.max_tile_size = 256;
        p.filter_width = 1;
        p.normal_offset = 1.5f;
        break;
    case ShadowQuality::Medium:
        p.cascade_count = 3;
        p.cascade_size = 2048;
        p.atlas_size = 4096;
        p.max_tile_size = 512;
        p.filter_width = 3;
        p.normal_offset = 2.0f;
        break;
    case ShadowQuality::High:
        p.cascade_count = kMaxShadowCascades;
        p.cascade_size = 2048;
        p.atlas_size = 8192;
        p.max_tile_size = 1024;
        p.filter_width = 5;
        p.normal_offset = 3.0f;
        break;
    }
    p.depth_bias = 1;
    p.depth_bias_slope = 1.0f;
    return p;
}

void SunMapExtent(const ShadowPreset& preset, u32* width, u32* height)
{
    *width = preset.cascade_count == 0 ? 0 : preset.cascade_size * (preset.cascade_count > 1 ? 2 : 1);
    *height = preset.cascade_count == 0 ? 0 : preset.cascade_size * (preset.cascade_count > 2 ? 2 : 1);
}

ResolvedShadows ResolveShadows(ShadowQuality requested, const rhi::DeviceCaps& caps)
{
    ResolvedShadows out;
    const u32 limit = caps.max_texture_dimension_2d;
    if (requested == ShadowQuality::Off || !HasShadowShaders(caps.shader_format) ||
        caps.depth_format == rhi::Format::Undefined || limit < 8 * kMinShadowTile)
    {
        return out;
    }
    out.quality = requested;
    out.preset = ShadowPresetOf(requested);
    u32 width = 0;
    u32 height = 0;
    SunMapExtent(out.preset, &width, &height);
    while (width > limit || height > limit)
    {
        out.preset.cascade_size /= 2;
        out.reduced = true;
        SunMapExtent(out.preset, &width, &height);
    }
    while (out.preset.atlas_size > limit)
    {
        // The tiles shrink with the atlas, so that as many lights fit as before.
        out.preset.atlas_size /= 2;
        out.preset.max_tile_size = Max(out.preset.max_tile_size / 2, kMinShadowTile);
        out.reduced = true;
    }
    return out;
}

}  // namespace vse::renderer
