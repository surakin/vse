// shadow.vert: a caster drawn into a tile of a shadow map (renderer::ShadowPass). Depth only: there is no fragment shader.
//
// Math
//   clip = view_projection * objects[instance].world * position
//
// Interface
//   vertex input  location 0: float3 position
//   set 0, binding 0: storage buffer of ObjectData (renderer::ObjectData, 128 bytes each), indexed by instance
//   push constant: float4x4 view_projection, the tile's view (renderer::ShadowView)

#include "target_common.slang"

struct ObjectData {
    float4x4 world;
    float4x4 normal;
};

struct Push {
    float4x4 view_projection;
};

[[vk::binding(0, 0)]] StructuredBuffer<ObjectData> objects ENGINE_REGISTER(t0, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

struct VertexInput {
    [[vk::location(0)]] float3 position : TEXCOORD0;
#ifdef ENGINE_OBJECT_INDEX_STREAM
    [[vk::location(15)]] uint instance : TEXCOORD15; // renderer::ObjectIndexStream (D3D12: no base instance)
#else
    uint instance : SV_VulkanInstanceID;
#endif
};

[shader("vertex")]
float4 main(VertexInput input) : SV_Position {
    return ENGINE_CLIP(mul(push.view_projection, mul(objects[input.instance].world, float4(input.position, 1.0))));
}
