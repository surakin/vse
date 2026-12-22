// tonemap.frag: exposure and a filmic operator, from the HDR light accumulation to the display target. Draw with
// fullscreen.vert. The target's format does the linear-to-sRGB conversion: render to an *_SRGB format (the swapchain's).
//
// Math (per channel, x = linear HDR * exposure)
//   mapped = clamp((x * (2.51 x + 0.03)) / (x * (2.43 x + 0.59) + 0.14), 0, 1)       Narkowicz's ACES fit
// The CPU twin is renderer::TonemapAces (engine/renderer/lighting.cpp).
//
// Interface
//   fragment input location 0: float2 uv (unused)
//   set 0, binding 0: sampled texture hdr (read with Load)
//   push constants (16 bytes): float exposure; 3 pad

#include "target_common.slang"  // ENGINE_REGISTER

[[vk::binding(0, 0)]] ENGINE_SCENE_TEXTURE hdr_tex ENGINE_REGISTER(t0, space0);

struct Push {
    float exposure;
    float pad0;
    float pad1;
    float pad2;
};
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct FragmentInput {
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 color : SV_Target0;
};

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
#ifdef ENGINE_MSAA
    // Each sample is mapped by itself and the results are averaged: averaging the light first would let one very
    // bright sample decide the whole pixel, and the edge would be hard again.
    uint width, height, samples;
    ENGINE_SCENE_DIMENSIONS(hdr_tex, width, height, samples);
    float3 sum = float3(0.0, 0.0, 0.0);
    for (uint i = 0u; i < samples; ++i) {
        float3 v = ENGINE_SCENE_LOAD(hdr_tex, int2(input.position.xy), int(i)).rgb * push.exposure;
        sum += saturate((v * (2.51 * v + 0.03)) / (v * (2.43 * v + 0.59) + 0.14));
    }
    float3 mapped = sum / float(samples);
#else
    float3 x = hdr_tex.Load(int3(int2(input.position.xy), 0)).rgb * push.exposure;
    float3 mapped = saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
#endif
    FragmentOutput output;
    output.color = float4(mapped, 1.0);
    return output;
}
