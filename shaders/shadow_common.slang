// shadow_common.slang: whether a lit point is in shadow. Included, never compiled on its own; the file that includes it
// declares nothing more, the bindings are here.
//
// A shadow view is one picture of the scene's depth seen from a light, in a tile of a shared depth texture. The buffer
// `shadow_views` holds what a pixel needs to look itself up in one:
//   m    = to_map * (world + normal * normal_offset, 1), divided by w     xy: texture coordinates in the whole map; z: depth
//   lit  = the share of the four texels around m.xy that are not nearer the light than m.z, with bilinear weights
// m.xy is clamped to the tile (half a texel inside), so a comparison never reads a neighbour's depth.
//
// The sun has several views, its cascades, one after another along the camera's axis. A point at distance d takes the
// first whose end is beyond d; from its blend distance on the cascade is mixed with the next one, and the last with no
// shadow at all.
// The CPU twins are renderer::ShadowCompare and renderer::SunShadow (engine/renderer/lighting.cpp).
//
// Bindings
//   set 1, binding 8: storage buffer of ShadowViewData (112 bytes each); 9: the sun's map; 10: a comparison sampler (less or
//   equal, linear). Without shadows 9 is a stand-in of one texel and no light names a view.

struct ShadowViewData {
    float4x4 to_map;  // scene space to the map: xy texture coordinates, z depth, all times w
    float4 bounds;    // the tile's part of the map a comparison may be centered in: smallest xy, largest xy
    float4 range;     // x: where the mix with the next begins; y: where the view ends (distances along the camera's axis);
                      // z: how far a point is moved along its normal, metres; w: 0
    float4 texel;     // xy: one texel of the map in texture coordinates; z: comparisons along a side of the filter; w: 0
};

[[vk::binding(8, 1)]] StructuredBuffer<ShadowViewData> shadow_views ENGINE_REGISTER(t8, space1);
[[vk::binding(9, 1)]] DepthTexture2D sun_map ENGINE_REGISTER(t9, space1);
[[vk::binding(10, 1)]] SamplerComparisonState shadow_smp ENGINE_REGISTER(s10, space1);

float ShadowCompare(DepthTexture2D map, ShadowViewData view, float3 world, float3 normal) {
    float4 m = mul(view.to_map, float4(world + normal * view.range.z, 1.0));
    float3 p = m.xyz / m.w;
    return map.SampleCmpLevelZero(shadow_smp, clamp(p.xy, view.bounds.xy, view.bounds.zw), saturate(p.z));
}

// How much of the sun reaches a point: 1 for all. `along` is its distance along the camera's axis.
float SunShadow(uint first, uint count, float along, float3 world, float3 normal) {
    for (uint i = 0u; i < count; ++i) {
        ShadowViewData view = shadow_views[first + i];
        if (along >= view.range.y) {
            continue;
        }
        float lit = ShadowCompare(sun_map, view, world, normal);
        if (along > view.range.x) {
            float next = i + 1u < count ? ShadowCompare(sun_map, shadow_views[first + i + 1u], world, normal) : 1.0;
            lit = lerp(lit, next, (along - view.range.x) / (view.range.y - view.range.x));
        }
        return lit;
    }
    return 1.0;
}
