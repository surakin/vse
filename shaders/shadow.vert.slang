// shadow.vert: a caster drawn into a tile of a shadow map (renderer::ShadowPass). An opaque caster has no fragment shader;
// a cut-out one is drawn with shadow.frag.
//
// Math
//   clip = view_projection * objects[instance].world * position
// Option SKINNED blends the position by up to four joint matrices first, as gbuffer.vert does; the palette offset is the
// translation x of the object's normal matrix (renderer::FrameResources::WriteObjects).
// Option ALPHA_TEST passes on what shadow.frag reads: the uv and, with VERTEX_COLOR, the vertex color's alpha.
// Option INSTANCED draws an instanced caster, as gbuffer.vert does: the instance index selects a record of the frame's
// instance buffer (renderer::GpuInstance) in place of the object buffer, and with ALPHA_TEST the vertex alpha is the
// alpha of the instance's tint. INSTANCED excludes SKINNED and VERTEX_COLOR.
// A morphed mesh needs nothing here: its vertices come from the morph pass's buffer.
//
// Interface
//   vertex input  location 0: float3 position; 3: float2 uv (ALPHA_TEST); 4: float4 color (ALPHA_TEST and VERTEX_COLOR);
//                 5: uint4 joints, 6: float4 weights (SKINNED)
//   vertex output location 0: float2 uv; 1: float alpha (both only with ALPHA_TEST)
//   set 0, binding 0: storage buffer of ObjectData (renderer::ObjectData, 128 bytes each), indexed by instance
//   set 1: the material (shadow.frag; only with ALPHA_TEST)
//   the set after those, binding 0: storage buffer of JointMatrix, 48 bytes each (SKINNED): 2 with ALPHA_TEST, else 1
//   the set after the material's (or set 1), binding 0: storage buffer of GpuInstance, 64 bytes each (INSTANCED)
//   push constant: float4x4 view_projection, the tile's view (renderer::ShadowView)
//
// permutation-options: SKINNED ALPHA_TEST VERTEX_COLOR INSTANCED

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

#ifdef SKINNED
// One joint matrix: the three rows of a 3x4 row-major matrix (renderer::kJointMatrixBytes).
struct JointMatrix {
    float4 row0;
    float4 row1;
    float4 row2;
};
#ifdef ALPHA_TEST
[[vk::binding(0, 2)]] StructuredBuffer<JointMatrix> joints ENGINE_REGISTER(t0, space2);
#else
[[vk::binding(0, 1)]] StructuredBuffer<JointMatrix> joints ENGINE_REGISTER(t0, space1);
#endif
#endif

#ifdef INSTANCED
// renderer::GpuInstance, as gbuffer.vert declares it: 16 words.
struct GpuInstance {
    float px; float py; float pz;
    float qx; float qy; float qz; float qw;
    float sx; float sy; float sz;
    float tr; float tg; float tb; float ta;
    uint custom;
    uint pad;
};
#ifdef ALPHA_TEST
[[vk::binding(0, 2)]] StructuredBuffer<GpuInstance> instances ENGINE_REGISTER(t0, space2);
#else
[[vk::binding(0, 1)]] StructuredBuffer<GpuInstance> instances ENGINE_REGISTER(t0, space1);
#endif

float3 RotateByQuaternion(float4 q, float3 v) {
    float3 u = q.xyz;
    return v + 2.0 * cross(u, cross(u, v) + q.w * v);
}
#endif

struct VertexInput {
    [[vk::location(0)]] float3 position : TEXCOORD0;
#ifdef ALPHA_TEST
    [[vk::location(3)]] float2 uv : TEXCOORD3;
#ifdef VERTEX_COLOR
    [[vk::location(4)]] float4 color : TEXCOORD4;
#endif
#endif
#ifdef SKINNED
    [[vk::location(5)]] uint4 joint_indices : TEXCOORD5;
    [[vk::location(6)]] float4 joint_weights : TEXCOORD6;
#endif
#ifdef ENGINE_OBJECT_INDEX_STREAM
    [[vk::location(15)]] uint instance : TEXCOORD15; // renderer::ObjectIndexStream (D3D12: no base instance)
#else
    uint instance : SV_VulkanInstanceID;
#endif
};

struct VertexOutput {
#ifdef ALPHA_TEST
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    [[vk::location(1)]] float alpha : TEXCOORD1;
#endif
    float4 position : SV_Position;
};

[shader("vertex")]
VertexOutput main(VertexInput input) {
    VertexOutput output;
#ifdef INSTANCED
    GpuInstance inst = instances[input.instance];
    float4 q = float4(inst.qx, inst.qy, inst.qz, inst.qw);
    float3 world = RotateByQuaternion(q, input.position * float3(inst.sx, inst.sy, inst.sz)) +
                   float3(inst.px, inst.py, inst.pz);
    output.position = ENGINE_CLIP(mul(push.view_projection, float4(world, 1.0)));
#else
    ObjectData object = objects[input.instance];
    float3 position = input.position;
#ifdef SKINNED
    uint base = (uint)(mul(object.normal, float4(0.0, 0.0, 0.0, 1.0)).x + 0.5);
    float3 skinned = float3(0.0, 0.0, 0.0);
    float4 p = float4(input.position, 1.0);
    for (int k = 0; k < 4; ++k) {
        JointMatrix m = joints[base + input.joint_indices[k]];
        skinned += input.joint_weights[k] * float3(dot(m.row0, p), dot(m.row1, p), dot(m.row2, p));
    }
    position = skinned;
#endif
    output.position = ENGINE_CLIP(mul(push.view_projection, mul(object.world, float4(position, 1.0))));
#endif
#ifdef ALPHA_TEST
    output.uv = input.uv;
#ifdef INSTANCED
    output.alpha = inst.ta;
#elif defined(VERTEX_COLOR)
    output.alpha = input.color.a;
#else
    output.alpha = 1.0;
#endif
#endif
    return output;
}
