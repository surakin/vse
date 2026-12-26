// shadow_common.slang: whether a lit point is in shadow. Included, never compiled on its own; the file that includes it
// declares nothing more, the bindings are here.
//
// A shadow view is one picture of the scene's depth seen from a light, in a tile of a shared depth texture. The buffer
// `shadow_views` holds what a pixel needs to look itself up in one:
//   m    = to_map * (world + normal * normal_offset, 1), divided by w     xy: texture coordinates in the whole map; z: depth
//   lit  = the weighted share of the texels around m.xy that are not nearer the light than m.z (ShadowFilter)
// The filter's width W is 1, 3 or 5 texels:
//   W = 1: the four texels around m.xy with bilinear weights, one comparison
//   else:  a tent W texels wide around m.xy; a texel weighs the part of the tent over it, in x times in y. That is W + 1
//          texels a side, read two at a time by the bilinear comparison: 4 comparisons for W = 3, 9 for W = 5
// Every comparison is clamped to the tile (half a texel inside), so none reads a neighbour's depth.
//
// The sun has several views, its cascades, one after another along the camera's axis. A point at distance d takes the
// first whose end is beyond d; from its blend distance on the cascade is mixed with the next one, and the last with no
// shadow at all.
// The CPU twins are renderer::ShadowFilter, renderer::ShadowCompare and renderer::SunShadow (engine/renderer/lighting.cpp).
//
// Bindings
//   set 1, binding 8: storage buffer of ShadowViewData (112 bytes each); 9: the sun's map; 10: a comparison sampler (less or
//   equal, linear); 11: the atlas of the spot and point lights' tiles. Without shadows 9 and 11 are a stand-in of one texel and no
//   light names a view.

struct ShadowViewData {
    float4x4 to_map;  // scene space to the map: xy texture coordinates, z depth, all times w
    float4 bounds;    // the tile's part of the map a comparison may be centered in: smallest xy, largest xy
    float4 range;     // x: where the mix with the next begins; y: where the view ends (distances along the camera's axis);
                      // z: how far a point is moved along its normal, metres;
                      // w: the same for each metre from a spot or point light (0 for the sun)
    float4 texel;     // xy: one texel of the map in texture coordinates; z: the filter's width in texels: 1, 3 or 5; w: 0
};

// An includer whose set 1 holds something else names the four bindings and their set before including.
#ifndef ENGINE_SHADOW_SET
#define ENGINE_SHADOW_SET 1
#define ENGINE_SHADOW_SPACE space1
#define ENGINE_SHADOW_VIEWS 8
#define ENGINE_SHADOW_VIEWS_REGISTER t8
#define ENGINE_SHADOW_SUN 9
#define ENGINE_SHADOW_SUN_REGISTER t9
#define ENGINE_SHADOW_SAMPLER 10
#define ENGINE_SHADOW_SAMPLER_REGISTER s10
#define ENGINE_SHADOW_ATLAS 11
#define ENGINE_SHADOW_ATLAS_REGISTER t11
#endif

[[vk::binding(ENGINE_SHADOW_VIEWS, ENGINE_SHADOW_SET)]]
StructuredBuffer<ShadowViewData> shadow_views ENGINE_REGISTER(ENGINE_SHADOW_VIEWS_REGISTER, ENGINE_SHADOW_SPACE);
[[vk::binding(ENGINE_SHADOW_SUN, ENGINE_SHADOW_SET)]]
DepthTexture2D sun_map ENGINE_REGISTER(ENGINE_SHADOW_SUN_REGISTER, ENGINE_SHADOW_SPACE);
[[vk::binding(ENGINE_SHADOW_SAMPLER, ENGINE_SHADOW_SET)]]
SamplerComparisonState shadow_smp ENGINE_REGISTER(ENGINE_SHADOW_SAMPLER_REGISTER, ENGINE_SHADOW_SPACE);
[[vk::binding(ENGINE_SHADOW_ATLAS, ENGINE_SHADOW_SET)]]
DepthTexture2D atlas_map ENGINE_REGISTER(ENGINE_SHADOW_ATLAS_REGISTER, ENGINE_SHADOW_SPACE);

// The part of a tent of area 1, from -half_width to half_width, that is left of x; for both axes.
float2 TentBefore(float2 x, float half_width) {
    float2 left = clamp(x + half_width, 0.0, half_width);
    float2 right = clamp(half_width - x, 0.0, half_width);
    float2 area = left * left + half_width * half_width - right * right;
    return area / (2.0 * half_width * half_width);
}

// How much of the light passes at a place of the map (texture coordinates) and a depth.
float ShadowFilter(DepthTexture2D map, ShadowViewData view, float2 uv, float depth) {
    if (view.texel.z < 2.0) {
        return map.SampleCmpLevelZero(shadow_smp, clamp(uv, view.bounds.xy, view.bounds.zw), depth);
    }
    float half_width = view.texel.z * 0.5;
    uint pairs = (uint(view.texel.z) + 1u) / 2u;
    float2 center = uv / view.texel.xy;
    float2 first = floor(center - half_width);
    float2 at[3];
    float2 weight[3];
    float2 before = float2(0.0, 0.0);
    for (uint i = 0u; i < pairs; ++i) {
        float2 left = first + 2.0 * float(i);
        float2 middle = TentBefore(left + 1.0 - center, half_width);
        float2 after = TentBefore(left + 2.0 - center, half_width);
        weight[i] = after - before;
        // Between the centers of the pair's texels, where the bilinear weights are the texels' own.
        float2 place = left + 0.5 + (after - middle) / max(weight[i], 1e-6);
        at[i] = clamp(place * view.texel.xy, view.bounds.xy, view.bounds.zw);
        before = after;
    }
    float lit = 0.0;
    for (uint y = 0u; y < pairs; ++y) {
        for (uint x = 0u; x < pairs; ++x) {
            lit += weight[x].x * weight[y].y * map.SampleCmpLevelZero(shadow_smp, float2(at[x].x, at[y].y), depth);
        }
    }
    return lit;
}

// The face of a point light's shadow a direction from the light looks into: ShadowFaceOf on the CPU.
uint PointShadowFace(float3 d) {
    float3 a = abs(d);
    if (a.x >= a.y && a.x >= a.z) {
        return d.x >= 0.0 ? 0u : 1u;
    }
    if (a.y >= a.z) {
        return d.y >= 0.0 ? 2u : 3u;
    }
    return d.z >= 0.0 ? 4u : 5u;
}

float ShadowCompare(DepthTexture2D map, ShadowViewData view, float3 world, float3 normal) {
    float offset = view.range.z;
    if (view.range.w > 0.0) {  // a light's view: a texel grows with the distance, which is the clip space's w
        offset += view.range.w * max(mul(view.to_map, float4(world, 1.0)).w, 0.0);
    }
    float4 m = mul(view.to_map, float4(world + normal * offset, 1.0));
    float3 p = m.xyz / m.w;
    // Behind a light or beside its picture nothing was drawn, so nothing shadows.
    if (view.range.w > 0.0 && (m.w <= 0.0 || any(p.xy < view.bounds.xy - view.texel.xy) || any(p.xy > view.bounds.zw + view.texel.xy))) {
        return 1.0;
    }
    return ShadowFilter(map, view, p.xy, saturate(p.z));
}

// The cascade a point at a distance along the camera's axis takes, or `count` beyond the last.
uint SunCascade(uint first, uint count, float along) {
    uint i = 0u;
    while (i < count && along >= shadow_views[first + i].range.y) {
        ++i;
    }
    return i;
}

// How much of the sun reaches a point: 1 for all. `along` is its distance along the camera's axis.
float SunShadow(uint first, uint count, float along, float3 world, float3 normal) {
    uint i = SunCascade(first, count, along);
    if (i >= count) {
        return 1.0;
    }
    ShadowViewData view = shadow_views[first + i];
    float lit = ShadowCompare(sun_map, view, world, normal);
    if (along > view.range.x) {
        float next = i + 1u < count ? ShadowCompare(sun_map, shadow_views[first + i + 1u], world, normal) : 1.0;
        lit = lerp(lit, next, (along - view.range.x) / (view.range.y - view.range.x));
    }
    return lit;
}
