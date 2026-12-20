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
[[vk::binding(5, 0)]] Texture2D<float4> scene_depth ENGINE_REGISTER(t5, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct FragmentInput {
    [[vk::location(0)]] float4 colour : TEXCOORD0;
    [[vk::location(1)]] float4 uv : TEXCOORD1;
    [[vk::location(2)]] float4 soft : TEXCOORD2;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 colour : SV_Target0;
};

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    // The sprite is sampled first: a discard before an implicit-derivative sample leaves its quad's derivatives undefined.
    float4 tex = sprite.Sample(sprite_sampler, input.uv.xy);
    if (input.soft.x > 0.0f) {
        tex = lerp(tex, sprite.Sample(sprite_sampler, input.uv.zw), input.soft.x);
    }
    const float scene = scene_depth.Load(int3(int(input.position.x), int(input.position.y), 0)).x;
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
    FragmentOutput output;
    if (input.soft.w < 0.5f) {
        output.colour = float4(input.colour.rgb * tex.rgb, input.colour.a * tex.a * fade);
    } else {
        output.colour = float4(input.colour.rgb * tex.rgb * (tex.a * fade), input.colour.a * tex.a * fade);
    }
    return output;
}
