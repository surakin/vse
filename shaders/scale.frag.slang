// scale.frag: the finished picture at the output's size, from the size the scene was drawn at. Draw with
// fullscreen.vert over the output. Both targets are sRGB views or both are not, so the filtering is in linear light.
//
//   drawn larger than shown (ratio > 1): a tent filter of radius `ratio` source texels, so every source texel counts
//   drawn smaller (ratio < 1):           bilinear
//
// Interface
//   fragment input location 0: float2 uv (unused)
//   set 0, binding 0: sampled texture source (read with Load)
//   push constants (16 bytes): float2 ratio (source size / output size); float2 source size

#include "target_common.slang"  // ENGINE_REGISTER

[[vk::binding(0, 0)]] Texture2D<float4> source_tex ENGINE_REGISTER(t0, space0);

struct Push {
    float2 ratio;
    float2 size;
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
    float2 centre = input.position.xy * push.ratio;  // in source texels; texel i is centred at i + 0.5
    float2 radius = max(push.ratio, float2(1.0, 1.0));
    int2 first = int2(floor(centre - radius - 0.5)) + int2(1, 1);
    int2 last = int2(ceil(centre + radius - 0.5)) - int2(1, 1);
    int2 limit = int2(push.size) - int2(1, 1);
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    float total = 0.0;
    for (int y = first.y; y <= last.y; ++y) {
        float wy = 1.0 - abs(float(y) + 0.5 - centre.y) / radius.y;
        for (int x = first.x; x <= last.x; ++x) {
            float w = wy * (1.0 - abs(float(x) + 0.5 - centre.x) / radius.x);
            sum += w * source_tex.Load(int3(clamp(int2(x, y), int2(0, 0), limit), 0));
            total += w;
        }
    }
    FragmentOutput output;
    output.color = sum / total;
    return output;
}
