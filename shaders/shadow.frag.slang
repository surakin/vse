// shadow.frag: the holes of an alpha-tested caster (renderer::ShadowPass). It writes no color; a texel that is not
// discarded keeps the depth of the triangle. Used with shadow.vert's ALPHA_TEST modules, for materials of the G-buffer
// templates; without ALPHA_TEST it does nothing, and the pass then draws without a fragment shader.
//
// Math: the alpha of gbuffer.frag, which must stay the same
//   uv'   = uv * albedo_uv.xy + albedo_uv.zw; with albedo_uv_outside.a > 0 it is kept half a texel inside the picture
//   alpha = base_color.a * sample(albedo_tex, uv').a * vertex alpha;  discard when alpha < alpha_cutoff
//
// Interface
//   input  location 0: float2 uv; 1: float vertex alpha (1 without vertex colors)
//   set 1: the material's bind group as gbuffer.frag declares it: binding 0 the parameter block, 1 albedo_tex, 3 the sampler
//
// permutation-options: ALPHA_TEST

#include "target_common.slang"  // ENGINE_REGISTER

#ifdef ALPHA_TEST
// The start of gbuffer.frag's MaterialParams, up to the last member read here.
struct MaterialParams {
    float4 base_color;
    float roughness;
    float metallic;
    float occlusion_strength;
    float alpha_cutoff;
    float occlusion;
    uint flags;
    float emissive_from_albedo;
    float4 albedo_uv;
    float4 albedo_uv_outside;
};

[[vk::binding(0, 1)]] ConstantBuffer<MaterialParams> material ENGINE_REGISTER(b0, space1);
[[vk::binding(1, 1)]] Texture2D albedo_tex ENGINE_REGISTER(t1, space1);
[[vk::binding(3, 1)]] SamplerState linear_sampler ENGINE_REGISTER(s3, space1);

struct FragmentInput {
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    [[vk::location(1)]] float alpha : TEXCOORD1;
};

[shader("fragment")]
void main(FragmentInput input) {
    float2 coord = input.uv * material.albedo_uv.xy + material.albedo_uv.zw;
    if (material.albedo_uv_outside.a > 0.0) {
        uint texture_width;
        uint texture_height;
        albedo_tex.GetDimensions(texture_width, texture_height);
        const float2 half_texel = 0.5 / float2(max(texture_width, 1u), max(texture_height, 1u));
        coord = clamp(coord, half_texel, 1.0 - half_texel);
    }
    if (material.base_color.a * albedo_tex.Sample(linear_sampler, coord).a * input.alpha < material.alpha_cutoff) {
        discard;
    }
}
#else
[shader("fragment")]
void main() {
}
#endif
