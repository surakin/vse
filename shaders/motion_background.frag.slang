// motion_background.frag: the camera's motion for the pixels no surface was drawn to. Draw with fullscreen.vert.
//
// Interface
//   fragment input location 0: float2 uv (unused)
//   set 0, binding 0: sampled texture depth (read with Load; 1 is the cleared far plane)
//   push constants (80 bytes): float4x4 reproject (previous view-projection times the inverse of this frame's);
//                              float2 1 / size; 2 pad

#include "target_common.slang"  // ENGINE_REGISTER
#include "gbuffer_common.slang"

[[vk::binding(0, 0)]] Texture2D<float> depth_tex ENGINE_REGISTER(t0, space0);

struct Push {
    float4x4 reproject;
    float2 texel;
    float2 pad;
};
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct FragmentInput {
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 motion : SV_Target0;
};

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    if (depth_tex.Load(int3(int2(input.position.xy), 0)) < 1.0) {
        discard;
    }
    float4 now = float4(input.position.xy * push.texel * 2.0 - 1.0, 1.0, 1.0);
    FragmentOutput output;
    output.motion = float4(ScreenMotion(now, mul(push.reproject, now)), 0.0, 1.0);
    return output;
}
