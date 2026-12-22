// smaa_edges.frag: the first pass of SMAA (Jimenez et al.): where the luma steps between a pixel and its left or top
// neighbour, with local contrast adaptation. Draw with fullscreen.vert into a cleared RG8 target.
//
// Interface
//   fragment input location 0: float2 uv (unused)
//   set 0, binding 0: sampled texture colour (the finished picture; read with Load)
//   output: r = edge to the left, g = edge above

#include "target_common.slang"  // ENGINE_REGISTER

[[vk::binding(0, 0)]] Texture2D<float4> colour_tex ENGINE_REGISTER(t0, space0);

struct FragmentInput {
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 edges : SV_Target0;
};

// The method compares displayed values, and an sRGB view hands the shader linear light.
float3 Encoded(float3 c) {
    return select(c <= float3(0.0031308), c * 12.92, 1.055 * pow(c, float3(1.0 / 2.4)) - 0.055);
}

float Luma(int2 p, int2 limit) {
    float3 c = colour_tex.Load(int3(clamp(p, int2(0, 0), limit), 0)).rgb;
    return dot(Encoded(saturate(c)), float3(0.2126, 0.7152, 0.0722));
}

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    uint width, height;
    colour_tex.GetDimensions(width, height);
    int2 limit = int2(int(width) - 1, int(height) - 1);
    int2 p = int2(input.position.xy);
    float l = Luma(p, limit);
    float left = Luma(p + int2(-1, 0), limit);
    float top = Luma(p + int2(0, -1), limit);
    float2 delta = abs(float2(l, l) - float2(left, top));
    float2 edges = step(float2(0.1, 0.1), delta);
    if (edges.x + edges.y == 0.0) {
        discard;
    }
    float right = Luma(p + int2(1, 0), limit);
    float bottom = Luma(p + int2(0, 1), limit);
    float2 highest = max(delta, abs(float2(l, l) - float2(right, bottom)));
    float left2 = Luma(p + int2(-2, 0), limit);
    float top2 = Luma(p + int2(0, -2), limit);
    highest = max(highest, abs(float2(left, top) - float2(left2, top2)));
    float strongest = max(highest.x, highest.y);
    edges *= step(float2(strongest, strongest), 2.0 * delta);  // an edge next to a much stronger one is dropped
    FragmentOutput output;
    output.edges = float4(edges, 0.0, 0.0);
    return output;
}
