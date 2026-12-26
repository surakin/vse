// particle.vert: one billboard per particle, from the particle storage buffer and the emitter's look curves. Draw non-indexed
// with 6 vertices and one instance per entry of the window (first_instance 0: the emitter's offsets travel in the push
// constants, because Direct3D 12 has no base instance); there is no vertex buffer.
//
// Per instance
//   index = sorted ? indices[instance] : window_first + instance        the particle's spawn index
//   slot  = index % capacity                                            its place in the ring
//   dead (flag set or age >= lifetime): a degenerate quad (all six vertices at one clip point outside the view)
//   t     = age * inv_lifetime
//   size  = size0 * size(t), height = size * size_y(t)                  the curves of the emitter
//   rgb   = colour0 * gradient(t).rgb, a = a0 * gradient(t).a * alpha(t)
//   rgb   = ... * tint * intensity                                      the emitter's tint, applied after the gradient
//   corner of the quad (-.5..+.5), placed by the alignment (push look.alignment):
//     0 camera: turned by the particle's rotation about the view axis, along the camera's right and up
//     1 horizontal: in the world's XZ plane, turned by the rotation about Y
//     2 vertical: upright, turned about Y to face the camera, no rotation
//     3 velocity: the long side along the velocity's projection on the view plane, grown by 1 + stretch * speed up to
//       the limit, no rotation
//   uv0, uv1: the flipbook frame of the age and the next one, mix: the weight of the second (0 unless blending)
// Output colour by blend mode (push `mode & 255`): 0 alpha: (rgb, a); 1 additive: (rgb * a, a); 2 premultiplied:
// (rgb * fade, a), fade being the gradient alpha times the alpha curve.
// The CPU twin is particles::EvaluateLook (the look), particles::FlipbookAt (the frames) and ModelQuad in
// tests/particles_render/particle_pass_test.cpp (the camera-aligned corner; the other alignments are checked by pictures).
//
// Interface
//   set 0, binding 0: storage buffer (read-only) { uint words[] }   the particle ring (GpuParticleArray layout)
//   set 0, binding 1: storage buffer (read-only) { uint indices[] } the sorted spawn indices (read when mode bit 8 is set)
//   set 0, binding 2: storage buffer (read-only) { Look look }      the emitter's look block at the bound offset
//   push constants (128 bytes, vertex and fragment stages): view_projection, right.xyz + eye.x, up.xyz + eye.y, stride,
//       capacity, window_first, mode, eye.z, near, far, unused
//   vertex output location 0: float4 colour; 1: float4 uv0.xy uv1.xy; 2: float4 (mix, soft distance, view depth, blend)

#include "target_common.slang"
#include "particle_common.slang"

#ifdef ENGINE_PARTICLE_LIT
#include "particle_lighting.slang"
#define ENGINE_SHADOW_SET 0
#define ENGINE_SHADOW_SPACE space0
#define ENGINE_SHADOW_VIEWS 7
#define ENGINE_SHADOW_VIEWS_REGISTER t7
#define ENGINE_SHADOW_SUN 8
#define ENGINE_SHADOW_SUN_REGISTER t8
#define ENGINE_SHADOW_SAMPLER 9
#define ENGINE_SHADOW_SAMPLER_REGISTER s9
#define ENGINE_SHADOW_ATLAS 10
#define ENGINE_SHADOW_ATLAS_REGISTER t10
#include "shadow_common.slang"

// One cascade at a centre. Unlike a lit surface, a centre can lie beside the picture (a large particle around the
// camera), where nothing was drawn: it is lit there, not given the edge texel's shadow.
float ParticleCascade(ShadowViewData view, float3 centre, float3 to_light) {
    const float4 m = mul(view.to_map, float4(centre + to_light * view.range.z, 1.0f));
    const float2 uv = m.xy / m.w;
    if (any(uv < view.bounds.xy - view.texel.xy) || any(uv > view.bounds.zw + view.texel.xy)) {
        return 1.0f;
    }
    return ShadowCompare(sun_map, view, centre, to_light);
}

// renderer::SunShadow with the rule above.
float ParticleSunShadow(uint first, uint count, float along, float3 centre, float3 to_light) {
    const uint i = SunCascade(first, count, along);
    if (i >= count) {
        return 1.0f;
    }
    const ShadowViewData view = shadow_views[first + i];
    float lit = ParticleCascade(view, centre, to_light);
    if (along > view.range.x) {
        const float next = i + 1u < count ? ParticleCascade(shadow_views[first + i + 1u], centre, to_light) : 1.0f;
        lit = lerp(lit, next, (along - view.range.x) / (view.range.y - view.range.x));
    }
    return lit;
}

// How much of each light reaches the particle's centre. The offset a comparison moves its point by goes toward the
// light: a particle has no surface of its own.
void ParticleShadows(float3 centre, float3 eye, out float sun, out float4 points) {
    const Lighting light = lighting_buf[0];
    sun = 1.0f;
    points = float4(1.0f, 1.0f, 1.0f, 1.0f);
    if (light.sun_views.y > 0) {
        sun = ParticleSunShadow(light.sun_views.x, light.sun_views.y, dot(centre - eye, light.forward.xyz), centre,
                        light.sun_direction.xyz);
    }
    const uint count = min(uint(light.ambient.w), kParticlePointLights);
    for (uint i = 0; i < count; ++i) {
        const uint first = light.point_views[i];
        const float3 d = centre - light.points[i].position_radius.xyz;
        const float length_squared = dot(d, d);
        if (first != kNoShadowViews && length_squared > 1.0e-12f) {
            points[i] = ShadowCompare(atlas_map, shadow_views[first + PointShadowFace(d)], centre,
                                      -d / sqrt(length_squared));
        }
    }
}
#endif

struct VertexInput {
    uint vertex : ENGINE_VERTEX_ID;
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
#ifdef ENGINE_PARTICLE_LIT
    [[vk::location(3)]] float3 world : TEXCOORD3;    // the corner's position, for the point lights
    [[vk::location(4)]] float3 radial : TEXCOORD4;   // in the quad's plane, from its centre, in half sizes
    [[vk::location(5)]] float3 to_eye : TEXCOORD5;   // unit, from the particle's centre
    [[vk::location(6)]] float4 points_lit : TEXCOORD6; // how much of each point light reaches the centre
    [[vk::location(7)]] float sun_lit : TEXCOORD7;     // the same for the sun
#endif
    float4 position : SV_Position;
};

[shader("vertex")]
VertexOutput main(VertexInput input) {
    VertexOutput output;
    output.colour = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.position = float4(2.0f, 2.0f, 2.0f, 1.0f);  // outside the view: the degenerate quad
#ifdef ENGINE_PARTICLE_LIT
    output.world = float3(0.0f, 0.0f, 0.0f);
    output.radial = float3(0.0f, 0.0f, 0.0f);
    output.to_eye = float3(0.0f, 0.0f, 1.0f);
    output.points_lit = float4(1.0f, 1.0f, 1.0f, 1.0f);
    output.sun_lit = 1.0f;
#endif
    const uint slot = ParticleSlot(input.instance);
    if (ParticleDead(slot)) {
        return output;
    }
    const float age = Load(kAge, slot);
    const float t = age * Load(kInvLifetime, slot);
    Look look = look_buf[0];
    const float width = Load(kSize, slot) * CurveEval(look.size, t);
    const float height = width * CurveEval(look.size_y, t);
    const Style style = look.style;

    // The two triangles of the quad: (0 1 2) and (0 2 3) over the corners below.
    const float2 kCorner[6] = {float2(-0.5f, -0.5f), float2(0.5f, -0.5f), float2(0.5f, 0.5f),
                               float2(-0.5f, -0.5f), float2(0.5f, 0.5f),  float2(-0.5f, 0.5f)};
    const float2 corner = kCorner[input.vertex];
    float2 c = corner * float2(width, height);
    const float3 position = float3(Load(kPositionX, slot), Load(kPositionX + 1, slot), Load(kPositionX + 2, slot)) +
                             float3(style.origin_x, style.origin_y, style.origin_z);
    const float3 eye = float3(push.right.w, push.up.w, push.eye_z);
    const float rot = Load(kRotation, slot);
    const float cs = cos(rot);
    const float sn = sin(rot);
    float3 axis_x = push.right.xyz;
    float3 axis_y = push.up.xyz;
    float2 r = float2(c.x * cs - c.y * sn, c.x * sn + c.y * cs);
    if (style.alignment == 1u) {
        axis_x = float3(1.0f, 0.0f, 0.0f);
        axis_y = float3(0.0f, 0.0f, -1.0f);
    } else if (style.alignment == 2u) {
        const float3 h = float3(eye.x - position.x, 0.0f, eye.z - position.z);
        const float hl = sqrt(h.x * h.x + h.z * h.z);
        if (hl > 1.0e-6f) {
            axis_x = float3(h.z / hl, 0.0f, -h.x / hl);
        }
        axis_y = float3(0.0f, 1.0f, 0.0f);
        r = c;
    } else if (style.alignment == 3u) {
        const float3 vel = float3(Load(kVelocityX, slot), Load(kVelocityX + 1, slot), Load(kVelocityX + 2, slot));
        const float2 sv = float2(dot(vel, push.right.xyz), dot(vel, push.up.xyz));
        const float sl = sqrt(sv.x * sv.x + sv.y * sv.y);
        float2 dir = float2(0.0f, 1.0f);
        if (sl > 1.0e-6f) {
            dir = float2(sv.x / sl, sv.y / sl);
        }
        const float speed = sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
        const float grow = min(1.0f + style.stretch * speed, style.stretch_limit);
        // The quad's long side (its x) runs along dir; its y across.
        r = float2(dir.x * c.x * grow - dir.y * c.y, dir.y * c.x * grow + dir.x * c.y);
    }
    const float3 world = position + axis_x * r.x + axis_y * r.y;
#ifdef ENGINE_PARTICLE_LIT
    {
        // The corner in half sizes, turned as the quad is, but without its width, height or stretch.
        const float2 h = corner * 2.0f;
        float2 q = float2(h.x * cs - h.y * sn, h.x * sn + h.y * cs);
        if (style.alignment == 2u) {
            q = h;
        } else if (style.alignment == 3u) {
            const float3 vel = float3(Load(kVelocityX, slot), Load(kVelocityX + 1, slot), Load(kVelocityX + 2, slot));
            const float2 sv = float2(dot(vel, push.right.xyz), dot(vel, push.up.xyz));
            const float sl = sqrt(sv.x * sv.x + sv.y * sv.y);
            const float2 dir = sl > 1.0e-6f ? float2(sv.x / sl, sv.y / sl) : float2(0.0f, 1.0f);
            q = float2(dir.x * h.x - dir.y * h.y, dir.y * h.x + dir.x * h.y);
        }
        output.world = world;
        output.radial = axis_x * q.x + axis_y * q.y;
        const float3 e = eye - position;
        const float el = sqrt(dot(e, e));
        output.to_eye = el > 1.0e-6f ? e / el : float3(0.0f, 0.0f, 1.0f);
        ParticleShadows(position, eye, output.sun_lit, output.points_lit);
    }
#endif
    output.position = ENGINE_CLIP(mul(push.view_projection, float4(world, 1.0f)));
    const float2 uv = float2(corner.x + 0.5f, 0.5f - corner.y);
    uint f0;
    uint f1;
    float mixw;
    Flipbook(style, t, f0, f1, mixw);
    const float2 uv0 = FrameUv(style, f0, uv);
    const float2 uv1 = FrameUv(style, f1, uv);
    output.colour = ParticleColour(look, slot, t);
#ifdef ENGINE_PARTICLE_DEBUG
    output.uv = float4(uv, uv);
#else
    output.uv = float4(uv0, uv1);
#endif
    output.soft = float4(mixw, style.soft_distance, output.position.w, float(push.mode & 255u));
    return output;
}
