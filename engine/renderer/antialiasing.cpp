#include "renderer/antialiasing.h"

#include "lang/scalar.h"

namespace vse::renderer
{

u32 ScaledExtent(u32 output, f32 scale, u32 limit)
{
    const f64 scaled = static_cast<f64>(output) * static_cast<f64>(scale);
    if (!(scaled >= 1.0))
    {
        return 1;
    }
    if (scaled >= static_cast<f64>(limit))
    {
        return limit;
    }
    return static_cast<u32>(LRound(static_cast<f32>(scaled)));
}

Vec2 TemporalJitter(u32 index)
{
    auto halton = [](u32 i, u32 base)
    {
        f32 value = 0.0f;
        f32 step = 1.0f;
        while (i != 0)
        {
            step /= static_cast<f32>(base);
            value += step * static_cast<f32>(i % base);
            i /= base;
        }
        return value;
    };
    const u32 at = index % 8 + 1;
    return Vec2(halton(at, 2) - 0.5f, halton(at, 3) - 0.5f);
}

AntiAliasing ResolveAntiAliasing(AntiAliasing requested, const rhi::DeviceCaps& caps)
{
    if (requested == AntiAliasing::Taa && caps.max_color_attachments < 5)
    {
        requested = AntiAliasing::Smaa;  // no room for the motion target
    }
    switch (requested)
    {
    case AntiAliasing::Smaa:
    case AntiAliasing::Taa:
        // The filters' shaders are SPIR-V only so far.
        return caps.shader_format == rhi::ShaderFormat::Spirv ? requested : AntiAliasing::Off;
    case AntiAliasing::Msaa2x:
    case AntiAliasing::Msaa4x:
    case AntiAliasing::Msaa8x:
        if (caps.shader_format != rhi::ShaderFormat::Spirv)
        {
            return AntiAliasing::Off;
        }
        // The next lower count the device has, else the filter.
        for (u32 samples = SamplesOf(requested); samples > 1; samples /= 2)
        {
            if ((caps.sample_counts & samples) != 0)
            {
                return samples == 8 ? AntiAliasing::Msaa8x : samples == 4 ? AntiAliasing::Msaa4x : AntiAliasing::Msaa2x;
            }
        }
        return AntiAliasing::Smaa;
    case AntiAliasing::Off: break;
    }
    return AntiAliasing::Off;
}

}  // namespace vse::renderer
