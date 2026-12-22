// particle.frag: the sprite texture, the depth test against the scene and the soft fade.
//
// Per pixel
//   scene = depth.Load(pixel)                  the G-buffer's depth; the particle is hidden where its depth is larger
//   fade  = saturate((linear(scene) - view_depth) / soft_distance)   when soft_distance > 0, else 1
//   tex   = mix(sprite(uv0), sprite(uv1), mix)                       the flipbook frame (and the next, when blending)
//   alpha mode:         (colour.rgb * tex.rgb, colour.a * tex.a * fade)
//   additive, premult.: (colour.rgb * tex.rgb * tex.a * fade, colour.a * tex.a * fade)
// linear(d) = near * far / (far - d * (far - near)): the view-space distance of a perspective camera's depth. The
// depth is a sampled texture because the render graph has no read-only depth attachment; the test is the shader's.
//
// Interface
//   set 0, binding 3: sprite texture; binding 4: its sampler; binding 5: the scene depth (read with Load)
//   push constants (128 bytes, shared with the vertex shader): only near and far are read here
//   fragment input location 0: float4 colour; 1: float4 uv0.xy uv1.xy; 2: float4 (mix, soft distance, view depth, blend)

#include "target_common.slang"

struct Push {
    float4x4 view_projection;
    float4 right;
    float4 up;
    uint stride;
    uint capacity;
    uint window_first;
    uint mode;
    float eye_z;
    float near_plane;
    float far_plane;
    float unused;
};

[[vk::binding(3, 0)]] Texture2D<float4> sprite ENGINE_REGISTER(t3, space0);
[[vk::binding(4, 0)]] SamplerState sprite_sampler ENGINE_REGISTER(s4, space0);
[[vk::binding(5, 0)]] ENGINE_SCENE_TEXTURE scene_depth ENGINE_REGISTER(t5, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct FragmentInput {
    [[vk::location(0)]] float4 colour : TEXCOORD0;
    [[vk::location(1)]] float4 uv : TEXCOORD1;
    [[vk::location(2)]] float4 soft : TEXCOORD2;
#ifdef ENGINE_PARTICLE_LIT
    [[vk::location(3)]] float3 world : TEXCOORD3;
    [[vk::location(4)]] float3 radial : TEXCOORD4;
    [[vk::location(5)]] float3 to_eye : TEXCOORD5;
#endif
    float4 position : SV_Position;
};

#ifdef ENGINE_PARTICLE_LIT
// The frame's lights as the pass wrote them (particles_render::ParticleLighting).
static const uint kParticlePointLights = 4;
struct PointLight {
    float4 position_radius;
    float4 radiance;
};
struct Lighting {
    float4 ambient;        // w: the number of point lights
    float4 sun_direction;  // from the surface to the light
    float4 sun_radiance;
    PointLight points[kParticlePointLights];
};
[[vk::binding(6, 0)]] StructuredBuffer<Lighting> lighting_buf ENGINE_REGISTER(t6, space0);

// Light wraps a little past the terminator, so that thin smoke is not black on the far side.
static const float kWrap = 0.5f;
float Wrapped(float3 n, float3 l) { return saturate((dot(n, l) + kWrap) / (1.0f + kWrap)); }

// The light that reaches a sphere impostor at a pixel: the normal of a ball of the quad's size.
float3 ParticleLight(FragmentInput input) {
    const Lighting light = lighting_buf[0];
    // A quad that does not face the eye (lying flat, standing upright) would skew the ball: take the offset across the
    // line of sight only.
    const float3 across = input.radial - input.to_eye * dot(input.radial, input.to_eye);
    const float r2 = dot(across, across);
    const float3 n = normalize(across + input.to_eye * sqrt(max(1.0f - r2, 0.0f)));
    float3 sum = light.ambient.xyz + light.sun_radiance.xyz * Wrapped(n, light.sun_direction.xyz);
    const uint count = min(uint(light.ambient.w), kParticlePointLights);
    for (uint i = 0; i < count; ++i) {
        const float3 d = light.points[i].position_radius.xyz - input.world;
        const float distance_to_light = sqrt(dot(d, d));
        const float q = distance_to_light / light.points[i].position_radius.w;
        const float window = saturate(1.0f - q * q * q * q);
        if (window > 0.0f && distance_to_light > 1.0e-6f) {
            const float attenuation = window * window / (distance_to_light * distance_to_light + 1.0f);
            sum += light.points[i].radiance.xyz * attenuation * Wrapped(n, d / distance_to_light);
        }
    }
    return sum;
}
#endif

struct FragmentOutput {
    [[vk::location(0)]] float4 colour : SV_Target0;
#ifdef ENGINE_PARTICLE_REACTIVE
    [[vk::location(1)]] float4 reactive : SV_Target1;
#endif
};

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    // The sprite is sampled first: a discard before an implicit-derivative sample leaves its quad's derivatives undefined.
    float4 tex = sprite.Sample(sprite_sampler, input.uv.xy);
    if (input.soft.x > 0.0f) {
        tex = lerp(tex, sprite.Sample(sprite_sampler, input.uv.zw), input.soft.x);
    }
    const float scene = 
#ifdef ENGINE_MSAA
        ENGINE_LOAD_MS(scene_depth, int2(int(input.position.x), int(input.position.y)), 0)
#else
        scene_depth.Load(int3(int(input.position.x), int(input.position.y), 0))
#endif
        .x;
    if (input.position.z > scene) {
        discard;
    }
    float fade = 1.0f;
    const float soft_distance = input.soft.y;
    if (soft_distance > 0.0f) {
        const float n = push.near_plane;
        const float f = push.far_plane;
        const float linear_scene = n * f / (f - scene * (f - n));
        fade = saturate((linear_scene - input.soft.z) / soft_distance);
    }
    float3 rgb = input.colour.rgb;
#ifdef ENGINE_PARTICLE_LIT
    rgb *= ParticleLight(input);
#endif
    FragmentOutput output;
    if (input.soft.w < 0.5f) {
        output.colour = float4(rgb * tex.rgb, input.colour.a * tex.a * fade);
    } else {
        output.colour = float4(rgb * tex.rgb * (tex.a * fade), input.colour.a * tex.a * fade);
    }
#ifdef ENGINE_PARTICLE_REACTIVE
    // The mask's red channel accumulates coverage under each blend mode's own state: alpha blending weighs the source
    // by its alpha, the other two add it as it is.
    float coverage = saturate(input.colour.a * tex.a * fade);
    if (input.soft.w < 0.5f) {
        output.reactive = float4(1.0, 0.0, 0.0, coverage);
    } else {
        coverage = max(coverage, saturate(max(output.colour.r, max(output.colour.g, output.colour.b))));
        output.reactive = float4(coverage, 0.0, 0.0, coverage);
    }
#endif
    return output;
}
