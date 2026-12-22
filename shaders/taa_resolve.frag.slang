// taa_resolve.frag: blends this frame's jittered light with the history of the frames before it. Draw with
// fullscreen.vert.
//
// Interface
//   fragment input location 0: float2 uv
//   set 0, binding 0: this frame's light; 1: the history; 2: screen motion; 3: the reactive mask; 4: a linear
//   clamping sampler
//   push constants (32 bytes): float4 sizes (output width, height, input width, height); float4 params (1 when the
//   history holds a picture, else 0; 3 pad)

#include "target_common.slang"  // ENGINE_REGISTER

[[vk::binding(0, 0)]] Texture2D<float4> current_tex ENGINE_REGISTER(t0, space0);
[[vk::binding(1, 0)]] Texture2D<float4> history_tex ENGINE_REGISTER(t1, space0);
[[vk::binding(2, 0)]] Texture2D<float2> motion_tex ENGINE_REGISTER(t2, space0);
[[vk::binding(3, 0)]] Texture2D<float> reactive_tex ENGINE_REGISTER(t3, space0);
[[vk::binding(4, 0)]] SamplerState linear_sampler ENGINE_REGISTER(s4, space0);

struct Push {
    float4 sizes;
    float4 params;
};
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct FragmentInput {
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 colour : SV_Target0;
};

static const float kNewWeight = 0.1;       // of this frame where the history holds
static const float kReactiveWeight = 0.8;  // of this frame where the mask is full

// The blend and the clamp work on compressed values, so that one very bright pixel does not outweigh its neighbours.
float3 Compress(float3 c) { return c / (1.0 + max(c.r, max(c.g, c.b))); }
float3 Expand(float3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1.0e-4); }
float3 ToYCoCg(float3 c) {
    return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0.0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25)));
}
float3 FromYCoCg(float3 c) { return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    const int2 last = int2(push.sizes.zw) - 1;
    const int2 at = clamp(int2(input.uv * push.sizes.zw), int2(0, 0), last);
    const float3 current = max(current_tex.Load(int3(at, 0)).rgb, float3(0.0, 0.0, 0.0));
    FragmentOutput output;
    output.colour = float4(current, 1.0);
    const float2 before = input.uv - motion_tex.Load(int3(at, 0));
    if (push.params.x < 0.5 || any(before < float2(0.0, 0.0)) || any(before > float2(1.0, 1.0))) {
        return output;
    }
    float3 low = float3(1.0e6, 1.0e6, 1.0e6);
    float3 high = -low;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const int2 p = clamp(at + int2(x, y), int2(0, 0), last);
            const float3 c = ToYCoCg(Compress(max(current_tex.Load(int3(p, 0)).rgb, float3(0.0, 0.0, 0.0))));
            low = min(low, c);
            high = max(high, c);
        }
    }
    const float3 history = max(history_tex.SampleLevel(linear_sampler, before, 0.0).rgb, float3(0.0, 0.0, 0.0));
    const float3 kept = FromYCoCg(clamp(ToYCoCg(Compress(history)), low, high));
    const float weight = lerp(kNewWeight, kReactiveWeight, saturate(reactive_tex.Load(int3(at, 0)) * 4.0));
    output.colour = float4(Expand(lerp(kept, Compress(current), weight)), 1.0);
    return output;
}
