// smaa_weights.frag: the second pass of SMAA (Jimenez et al.), orthogonal patterns only: along each edge, find both ends
// and look up how much of each side to blend. Draw with fullscreen.vert into an RGBA8 target.
//
// Interface
//   fragment input location 0: float2 uv (unused)
//   set 0, binding 0: sampled texture edges       binding 1: area table (160 x 560 RG8)
//   set 0, binding 2: search table (64 x 16 R8)   binding 3: a linear, clamping sampler
//   push constants (16 bytes): 1 / width, 1 / height, width, height

#include "target_common.slang"  // ENGINE_REGISTER

[[vk::binding(0, 0)]] Texture2D<float4> edges_tex ENGINE_REGISTER(t0, space0);
[[vk::binding(1, 0)]] Texture2D<float4> area_tex ENGINE_REGISTER(t1, space0);
[[vk::binding(2, 0)]] Texture2D<float4> search_tex ENGINE_REGISTER(t2, space0);
[[vk::binding(3, 0)]] SamplerState linear_sampler ENGINE_REGISTER(s3, space0);

struct Push {
    float4 metrics;
};
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct FragmentInput {
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 weights : SV_Target0;
};

static const float kSearchSteps = 16.0;
static const float2 kAreaTexel = float2(1.0 / 160.0, 1.0 / 560.0);

float2 Edges(float2 at) {
    return edges_tex.SampleLevel(linear_sampler, at, 0.0).rg;
}

// How much of the last search step, which covered two pixels, belongs to the line.
float SearchLength(float2 e, float side) {
    float2 scale = float2(33.0 - 1.0, -33.0 + 1.0) / float2(64.0, 16.0);
    float2 bias = (float2(66.0 * side, 33.0) + float2(0.5, -0.5)) / float2(64.0, 16.0);
    return search_tex.SampleLevel(linear_sampler, scale * e + bias, 0.0).r;
}

// The fetches lie between four edges, so that their bilinear value says which of them are set; a search goes on
// while the line is unbroken and no edge crosses it.
float SearchLeft(float2 at, float end) {
    float2 e = float2(0.0, 1.0);
    while (at.x > end && e.g > 0.8281 && e.r == 0.0) {
        e = Edges(at);
        at.x -= 2.0 * push.metrics.x;
    }
    return at.x + push.metrics.x * (3.25 - (255.0 / 127.0) * SearchLength(e, 0.0));
}

float SearchRight(float2 at, float end) {
    float2 e = float2(0.0, 1.0);
    while (at.x < end && e.g > 0.8281 && e.r == 0.0) {
        e = Edges(at);
        at.x += 2.0 * push.metrics.x;
    }
    return at.x - push.metrics.x * (3.25 - (255.0 / 127.0) * SearchLength(e, 0.5));
}

float SearchUp(float2 at, float end) {
    float2 e = float2(1.0, 0.0);
    while (at.y > end && e.r > 0.8281 && e.g == 0.0) {
        e = Edges(at);
        at.y -= 2.0 * push.metrics.y;
    }
    return at.y + push.metrics.y * (3.25 - (255.0 / 127.0) * SearchLength(e.gr, 0.0));
}

float SearchDown(float2 at, float end) {
    float2 e = float2(1.0, 0.0);
    while (at.y < end && e.r > 0.8281 && e.g == 0.0) {
        e = Edges(at);
        at.y += 2.0 * push.metrics.y;
    }
    return at.y - push.metrics.y * (3.25 - (255.0 / 127.0) * SearchLength(e.gr, 0.5));
}

// The areas for an edge whose ends are `distance` (square roots) away with crossing edges e1 and e2.
float2 Area(float2 distance, float e1, float e2) {
    float2 texel = 16.0 * round(4.0 * float2(e1, e2)) + distance;
    return area_tex.SampleLevel(linear_sampler, kAreaTexel * (texel + 0.5), 0.0).rg;
}

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    float2 uv = input.position.xy * push.metrics.xy;
    float2 pixel = input.position.xy;
    float4 weights = float4(0.0, 0.0, 0.0, 0.0);
    float2 e = Edges(uv);
    if (e.g > 0.0) {  // an edge above: search along it both ways
        float2 row = float2(0.0, uv.y - 0.25 * push.metrics.y);
        float left = SearchLeft(uv + push.metrics.xy * float2(-0.25, -0.125),
                                uv.x - push.metrics.x * (0.25 + 2.0 * kSearchSteps));
        float e1 = Edges(float2(left, row.y)).r;
        float right = SearchRight(uv + push.metrics.xy * float2(1.25, -0.125),
                                  uv.x + push.metrics.x * (1.25 + 2.0 * kSearchSteps));
        float2 d = abs(round(push.metrics.z * float2(left, right) - pixel.xx));
        float e2 = Edges(float2(right + push.metrics.x, row.y)).r;
        weights.rg = Area(sqrt(d), e1, e2);
    }
    if (e.r > 0.0) {  // an edge to the left
        float column = uv.x - 0.25 * push.metrics.x;
        float up = SearchUp(uv + push.metrics.xy * float2(-0.125, -0.25),
                            uv.y - push.metrics.y * (0.25 + 2.0 * kSearchSteps));
        float e1 = Edges(float2(column, up)).g;
        float down = SearchDown(uv + push.metrics.xy * float2(-0.125, 1.25),
                                uv.y + push.metrics.y * (1.25 + 2.0 * kSearchSteps));
        float2 d = abs(round(push.metrics.w * float2(up, down) - pixel.yy));
        float e2 = Edges(float2(column, down + push.metrics.y)).g;
        weights.ba = Area(sqrt(d), e1, e2);
    }
    FragmentOutput output;
    output.weights = weights;
    return output;
}
