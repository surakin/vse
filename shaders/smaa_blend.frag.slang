// smaa_blend.frag: the third pass of SMAA (Jimenez et al.): each pixel takes some of its neighbour across the edge, by
// the weights of the second pass, in linear light. Draw with fullscreen.vert.
//
// Interface
//   fragment input location 0: float2 uv (unused)
//   set 0, binding 0: sampled texture colour     binding 1: sampled texture weights
//   set 0, binding 2: a linear, clamping sampler
//   push constants (16 bytes): 1 / width, 1 / height, width, height

#include "target_common.slang"  // ENGINE_REGISTER

[[vk::binding(0, 0)]] Texture2D<float4> colour_tex ENGINE_REGISTER(t0, space0);
[[vk::binding(1, 0)]] Texture2D<float4> weights_tex ENGINE_REGISTER(t1, space0);
[[vk::binding(2, 0)]] SamplerState linear_sampler ENGINE_REGISTER(s2, space0);

struct Push {
    float4 metrics;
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
    float2 uv = input.position.xy * push.metrics.xy;
    // a: what the right neighbour says about us (x), the one below (y), then our own left (z) and top (w).
    float right = weights_tex.SampleLevel(linear_sampler, uv + float2(push.metrics.x, 0.0), 0.0).a;
    float below = weights_tex.SampleLevel(linear_sampler, uv + float2(0.0, push.metrics.y), 0.0).g;
    float4 own = weights_tex.SampleLevel(linear_sampler, uv, 0.0);
    float4 a = float4(right, below, own.z, own.x);
    FragmentOutput output;
    if (a.x + a.y + a.z + a.w < 1e-5) {
        output.color = colour_tex.Load(int3(int2(input.position.xy), 0));
        return output;
    }
    bool horizontal = max(a.x, a.z) > max(a.y, a.w);
    float2 weight = horizontal ? a.xz : a.yw;
    float2 first = horizontal ? float2(a.x, 0.0) : float2(0.0, a.y);
    float2 second = horizontal ? float2(a.z, 0.0) : float2(0.0, a.w);
    weight /= weight.x + weight.y;
    // Half a texel of a bilinear fetch mixes the two pixels in the proportion of the offset.
    float4 color = weight.x * colour_tex.SampleLevel(linear_sampler, uv + first * push.metrics.xy, 0.0);
    color += weight.y * colour_tex.SampleLevel(linear_sampler, uv - second * push.metrics.xy, 0.0);
    output.color = color;
    return output;
}
