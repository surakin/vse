// shadow_debug.frag: shows the sun's cascades and its map, for debugging (renderer::ShadowDebugView). Draw with
// fullscreen.vert.
//
// Math
//   world = inverse_view_projection * (2 * uv - 1, depth, 1), divided by w     (background, depth 1: black)
//   out   = the color of the cascade that serves the point (red, green, blue, yellow; grey beyond the last)
//           * (0.15 + 0.85 * SunShadow), or * 0.15 where the surface faces away from the sun
//   In the lower left corner, corner.xy pixels large: the whole map, its depth as grey (0, nearest the sun, is black).
//
// Interface
//   fragment input location 0: float2 uv
//   set 0, binding 0: normal; 1: depth (sampled textures, read with Load)
//   set 1, bindings 8 to 10: the shadow views, the sun's map and its sampler (shadow_common.slang)
//   push constants (112 bytes): float4x4 inverse_view_projection; float4 axis (xyz the camera's forward axis, w minus the
//       camera's distance along it); float4 to_light; uint first_view, view_count; uint corner_width, corner_height

#include "target_common.slang"  // ENGINE_REGISTER
#include "gbuffer_common.slang"
#include "shadow_common.slang"

[[vk::binding(0, 0)]] Texture2D<float4> normal_tex ENGINE_REGISTER(t0, space0);
[[vk::binding(1, 0)]] Texture2D<float4> depth_tex ENGINE_REGISTER(t1, space0);

struct Push {
    float4x4 inverse_view_projection;
    float4 axis;
    float4 to_light;
    uint first_view;
    uint view_count;
    uint corner_width;
    uint corner_height;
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
    FragmentOutput output;
    int2 pixel = int2(input.position.xy);
    uint width, height;
    depth_tex.GetDimensions(width, height);
    int2 corner = int2(pixel.x, pixel.y - int(height) + int(push.corner_height));
    if (corner.y >= 0 && corner.x < int(push.corner_width)) {
        uint map_width, map_height;
        sun_map.GetDimensions(map_width, map_height);
        float2 place = (float2(corner) + 0.5) / float2(push.corner_width, push.corner_height);
        float d = sun_map.Load(int3(int2(place * float2(map_width, map_height)), 0));
        output.color = float4(d, d, d, 1.0);
        return output;
    }
    float depth = depth_tex.Load(int3(pixel, 0)).r;
    if (depth >= 1.0) {
        output.color = float4(0.0, 0.0, 0.0, 1.0);
        return output;
    }
    float2 ndc = input.position.xy / float2(width, height) * 2.0 - 1.0;
    float4 clip = mul(push.inverse_view_projection, float4(ndc, depth, 1.0));
    float3 world = clip.xyz / clip.w;
    float3 normal = OctDecode(normal_tex.Load(int3(pixel, 0)).rg);
    float along = dot(push.axis.xyz, world) + push.axis.w;
    uint cascade = SunCascade(push.first_view, push.view_count, along);
    float3 color = float3(0.5, 0.5, 0.5);
    if (cascade < push.view_count) {
        color = cascade == 0u ? float3(1.0, 0.2, 0.2) : cascade == 1u ? float3(0.2, 1.0, 0.2)
              : cascade == 2u ? float3(0.3, 0.3, 1.0) : float3(1.0, 1.0, 0.2);
    }
    float lit = 0.0;
    if (dot(normal, push.to_light.xyz) > 0.0) {
        lit = SunShadow(push.first_view, push.view_count, along, world, normal);
    }
    output.color = float4(color * (0.15 + 0.85 * lit), 1.0);
    return output;
}
