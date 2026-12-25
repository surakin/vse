// lighting.frag: the deferred lighting pass for directional and ambient light. Draw with fullscreen.vert; writes the HDR
// light accumulation target (RGBA16_Float).
//
// Per pixel
//   depth = depth_tex[pixel]; depth >= 1 is background: the fragment is discarded (the target was cleared to black).
//   ndc   = (2 * (pixel + 0.5) / size - 1, depth)             size = the depth texture's extent; Vulkan clip space: x right, y down, depth 0..1
//   world = inverse_view_projection * (ndc, 1), divided by w  the projection's Y flip is already in the inverse, so the
//                                                             pixel row is used as it is (no second flip)
//   N     = OctDecode(normal.rg); albedo.rgb, occlusion = albedo.a; roughness, metallic = material.rg; flags = material.a * 255 (bit 0: unlit)
//   V     = normalize(camera_position - world)
//   color = ShadeAmbient(ambient) + sum over directional lights of ShadeLight(L = light.direction, radiance = light.color)
//             * SunShadow for a light that has shadow views
//           + ShadeSkyReflection(sky colour, intensity)        (the constant environment reflection, 0 by default)
//           + emissive.rgb                                     (the G-buffer's emissive target, added here once)
// The lighting model is in lighting_common.slang.
//
// Interface
//   fragment input location 0: float2 uv (unused; the pixel comes from SV_Position)
//   set 0, binding 0: uniform buffer FrameData (renderer::FrameData, 448 bytes)
//   set 1, binding 0: albedo; 1: normal; 2: material; 3: depth (sampled textures, read with Load); 4: storage buffer of
//       LightData (64 bytes each, directional lights first); 5: emissive (sampled texture, read with Load)
//   set 1, bindings 8 to 10: the shadow views, the sun's map and its sampler (shadow_common.slang)
//   set 1, binding 6: the environment cube (sampled texture, 1 x 1 black when none is set); 7: its sampler
//   push constants (64 bytes): float4 ambient (rgb; a = sky reflection intensity); uint directional_count; float sky_r, sky_g, sky_b;
//       float4 env (enabled, ambient intensity, highest mip, ambient mip); float4 env_rot (cos, sin, 0, 0)

#include "target_common.slang"  // ENGINE_REGISTER
#include "gbuffer_common.slang"
#include "lighting_common.slang"
#include "shadow_common.slang"

struct FrameData {
    float4x4 view;
    float4x4 projection;
    float4x4 view_projection;
    float4x4 inverse_view_projection;
    float4 camera_position;
    float4 viewport;
    float4 time;
};

struct LightData {
    float4 direction;
    float4 color;
    float4 position_radius;
    uint4 shadow;  // x: the light's first shadow view, y: how many it has (0: no shadow)
};

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame ENGINE_REGISTER(b0, space0);
[[vk::binding(0, 1)]] ENGINE_SCENE_TEXTURE albedo_tex ENGINE_REGISTER(t0, space1);
[[vk::binding(1, 1)]] ENGINE_SCENE_TEXTURE normal_tex ENGINE_REGISTER(t1, space1);
[[vk::binding(2, 1)]] ENGINE_SCENE_TEXTURE material_tex ENGINE_REGISTER(t2, space1);
[[vk::binding(3, 1)]] ENGINE_SCENE_TEXTURE depth_tex ENGINE_REGISTER(t3, space1);
[[vk::binding(4, 1)]] StructuredBuffer<LightData> lights ENGINE_REGISTER(t4, space1);
[[vk::binding(5, 1)]] ENGINE_SCENE_TEXTURE emissive_tex ENGINE_REGISTER(t5, space1);
[[vk::binding(6, 1)]] TextureCube<float4> env_tex ENGINE_REGISTER(t6, space1);
[[vk::binding(7, 1)]] SamplerState env_smp ENGINE_REGISTER(s7, space1);

struct Push {
    float4 ambient;            // rgb: the ambient light; a: the sky reflection's intensity (0: no reflection)
    uint directional_count;
    float sky_r;               // linear rgb of the sky the lit surfaces reflect (three scalars: a float3 would move to offset 32)
    float sky_g;
    float sky_b;
    float4 env;                // x: 1 when the environment cube is the sky; y: its ambient intensity; z: its highest mip; w: the mip the ambient reads
    float4 env_rot;            // x: cos, y: sin of the sky's rotation about +Y
};
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct FragmentInput {
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 color : SV_Target0;
};

// The cube's own space for a world direction: turned by minus the sky's rotation about +Y (renderer::SkyCubeDirection).
float3 EnvRotate(float3 d) {
    return float3(push.env_rot.x * d.x - push.env_rot.y * d.z, d.y, push.env_rot.y * d.x + push.env_rot.x * d.z);
}

[shader("fragment")]
#ifdef ENGINE_MSAA
FragmentOutput main(FragmentInput input, uint sample_index : SV_SampleIndex) {
#else
FragmentOutput main(FragmentInput input) {
#endif
    int2 pixel = int2(input.position.xy);
    float depth = ENGINE_SCENE_LOAD(depth_tex, pixel, sample_index).r;
    if (depth >= 1.0) {
        discard;
    }
    uint width, height;
#ifdef ENGINE_MSAA
    uint sample_count;
    ENGINE_SCENE_DIMENSIONS(depth_tex, width, height, sample_count);
#else
    depth_tex.GetDimensions(width, height);
#endif
    float2 ndc_xy = input.position.xy / float2(width, height) * 2.0 - 1.0;
    float4 clip = mul(frame.inverse_view_projection, float4(ndc_xy, depth, 1.0));
    float3 world = clip.xyz / clip.w;

    float4 albedo_texel = ENGINE_SCENE_LOAD(albedo_tex, pixel, sample_index);
    float4 material_texel = ENGINE_SCENE_LOAD(material_tex, pixel, sample_index);
    FragmentOutput output;
    // An unlit material (flags bit 0, KHR_materials_unlit) is its base colour: no ambient, light or emissive term.
    if ((uint(round(material_texel.a * 255.0)) & 1u) != 0u) {
        output.color = float4(albedo_texel.rgb, 1.0);
        return output;
    }
    float3 material = material_texel.rgb;
    Surface s;
    s.albedo = albedo_texel.rgb;
    s.occlusion = albedo_texel.a;
    s.normal = OctDecode(ENGINE_SCENE_LOAD(normal_tex, pixel, sample_index).rg);
    s.roughness = material.r;
    s.metallic = material.g;

    float3 V = normalize(frame.camera_position.xyz - world);
    float3 color = ShadeAmbient(s, push.ambient.rgb);
    for (uint i = 0u; i < push.directional_count; ++i) {
        LightData light = lights[i];
        float lit = 1.0;
        if (light.shadow.y != 0u && dot(s.normal, light.direction.xyz) > 0.0) {
            float along = -mul(frame.view, float4(world, 1.0)).z;
            lit = SunShadow(light.shadow.x, light.shadow.y, along, world, s.normal);
        }
        color += ShadeLight(s, V, light.direction.xyz, light.color.rgb) * lit;
    }
    if (push.env.x > 0.5) {
        // The sky is the environment cube: the reflection reads the mip the roughness picks, the ambient a blurry one at
        // the normal (push.ambient.rgb is 0 then when the cube replaces the flat ambient).
        float3 R = reflect(-V, s.normal);
        float3 reflected = env_tex.SampleLevel(env_smp, EnvRotate(R), s.roughness * push.env.z).rgb;
        color += ShadeSkyReflection(s, V, reflected, push.ambient.a);
        color += ShadeAmbient(s, env_tex.SampleLevel(env_smp, EnvRotate(s.normal), push.env.w).rgb * push.env.y);
    } else {
        color += ShadeSkyReflection(s, V, float3(push.sky_r, push.sky_g, push.sky_b), push.ambient.a);
    }
    color += ENGINE_SCENE_LOAD(emissive_tex, pixel, sample_index).rgb;
    output.color = float4(color, 1.0);
    return output;
}
