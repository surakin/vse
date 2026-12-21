// particle_mesh.vert: one mesh per particle, from the particle storage buffer and the emitter's look curves. Draw indexed
// with the mesh's indices and one instance per entry of the window (first_instance 0: the emitter's offsets travel in
// the push constants, because Direct3D 12 has no base instance). The mesh's vertices come from its own vertex buffer
// (binding 0, the standard layout: position at location 0, uv at location 3); the other attributes are not read.
//
// Per instance (the particle and its look as in particle.vert, shared through particle_common.slang)
//   dead: every vertex at one clip point outside the view
//   scale = size * size(t), the height (the mesh's y) times size_y(t)
//   orientation by the alignment (push look.alignment):
//     0 camera, 1 horizontal, 2 vertical: the mesh is not a billboard: it stands upright and turns about the world's
//       Y axis by the particle's rotation (x = (cos, 0, -sin), y up, z = (sin, 0, cos))
//     3 velocity: the mesh's +Z along the velocity (+Z when it stands still), spun about it by the rotation; its z is
//       grown by 1 + stretch * speed up to the limit
//   world = position + R * (vertex * (scale, scale * size_y, scale * grow))
//   uv0, uv1: the mesh's uv inside the flipbook frame of the age and the next one, as particle.vert
// The colour is the one of particle.vert (ParticleColour); the fragment shader is particle.frag, so the sprite texture
// is the mesh's texture, a mesh is tested against the scene's depth in the fragment shader, and a soft particle fades.
// The meshes of one emitter are drawn in the sorted order and back faces are culled (the pass has no depth buffer of
// its own, so the order is what keeps the meshes in front of each other).
//
// Interface: as particle.vert (set 0 bindings 0-5, the same push constants), plus the vertex buffer.
//   vertex output location 0: float4 colour; 1: float4 uv0.xy uv1.xy; 2: float4 (mix, soft distance, view depth, blend)

#include "target_common.slang"
#include "particle_common.slang"

struct VertexInput {
    [[vk::location(0)]] float3 position : TEXCOORD0;
    [[vk::location(3)]] float2 uv : TEXCOORD3;
#ifdef ENGINE_OBJECT_INDEX_STREAM
    uint instance : SV_InstanceID;
#else
    uint instance : SV_VulkanInstanceID;
#endif
};

struct VertexOutput {
    [[vk::location(0)]] float4 colour : TEXCOORD0;
    [[vk::location(1)]] float4 uv : TEXCOORD1;
    [[vk::location(2)]] float4 soft : TEXCOORD2;
    float4 position : SV_Position;
};

[shader("vertex")]
VertexOutput main(VertexInput input) {
    VertexOutput output;
    output.colour = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.uv = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.soft = float4(0.0f, 0.0f, 1.0f, 0.0f);
    output.position = float4(2.0f, 2.0f, 2.0f, 1.0f);  // outside the view: the degenerate mesh
    const uint slot = ParticleSlot(input.instance);
    if (ParticleDead(slot)) {
        return output;
    }
    const float t = Load(kAge, slot) * Load(kInvLifetime, slot);
    Look look = look_buf[0];
    const Style style = look.style;
    const float scale = Load(kSize, slot) * CurveEval(look.size, t);
    float3 s = float3(scale, scale * CurveEval(look.size_y, t), scale);
    const float3 position = float3(Load(kPositionX, slot), Load(kPositionX + 1, slot), Load(kPositionX + 2, slot)) +
                             float3(style.origin_x, style.origin_y, style.origin_z);
    const float rot = Load(kRotation, slot);
    const float cs = cos(rot);
    const float sn = sin(rot);
    float3 ax = float3(cs, 0.0f, -sn);
    float3 ay = float3(0.0f, 1.0f, 0.0f);
    float3 az = float3(sn, 0.0f, cs);
    if (style.alignment == 3u) {
        const float3 vel = float3(Load(kVelocityX, slot), Load(kVelocityX + 1, slot), Load(kVelocityX + 2, slot));
        const float speed = sqrt(dot(vel, vel));
        float3 z = float3(0.0f, 0.0f, 1.0f);
        if (speed > 1.0e-6f) {
            z = vel / speed;
        }
        float3 reference = float3(0.0f, 1.0f, 0.0f);
        if (abs(z.y) > 0.999f) {
            reference = float3(1.0f, 0.0f, 0.0f);
        }
        const float3 x0 = normalize(cross(reference, z));
        const float3 y0 = cross(z, x0);
        ax = x0 * cs + y0 * sn;
        ay = y0 * cs - x0 * sn;
        az = z;
        s.z *= min(1.0f + style.stretch * speed, style.stretch_limit);
    }
    const float3 local = input.position * s;
    const float3 world = position + ax * local.x + ay * local.y + az * local.z;
    output.position = ENGINE_CLIP(mul(push.view_projection, float4(world, 1.0f)));
    uint f0;
    uint f1;
    float mixw;
    Flipbook(style, t, f0, f1, mixw);
    output.colour = ParticleColour(look, slot, t);
    output.uv = float4(FrameUv(style, f0, input.uv), FrameUv(style, f1, input.uv));
    output.soft = float4(mixw, style.soft_distance, output.position.w, float(push.mode & 255u));
    return output;
}
