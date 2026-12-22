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

AntiAliasing ResolveAntiAliasing(AntiAliasing requested, const rhi::DeviceCaps& caps)
{
    if (requested == AntiAliasing::Taa && caps.max_color_attachments < 5)
    {
        requested = AntiAliasing::Smaa;  // no room for the motion target
    }
    switch (requested)
    {
    case AntiAliasing::Smaa:
        // The filter's shaders are SPIR-V only so far.
        return caps.shader_format == rhi::ShaderFormat::Spirv ? AntiAliasing::Smaa : AntiAliasing::Off;
    case AntiAliasing::Taa:     // no temporal resolve yet
    case AntiAliasing::Msaa2x:  // no multisampled targets yet
    case AntiAliasing::Msaa4x:
    case AntiAliasing::Msaa8x:
    case AntiAliasing::Off: break;
    }
    return AntiAliasing::Off;
}

}  // namespace vse::renderer
