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

struct Curve16 {
    uint count;
    float t[16];
    float v[16];
};

struct Gradient8 {
    uint count;
    float t[8];
    float r[8];
    float g[8];
    float b[8];
    float a[8];
};

struct Style {
    uint columns;
    uint rows;
    uint cycles;
    uint blend;
    float soft_distance;
    uint alignment;
    float stretch;
    float stretch_limit;
    float tint_r, tint_g, tint_b;
    float intensity;
};

struct Look {
    Curve16 size;
    Curve16 size_y;
    Curve16 alpha;
    Gradient8 colour;
    Style style;
};

struct Push {
    float4x4 view_projection;
    float4 right;  // xyz: the camera's right; w: the eye's x
    float4 up;     // xyz: the camera's up; w: the eye's y
    uint stride;
    uint capacity;
    uint window_first;
    uint mode;
    float eye_z;
    float near_plane;
    float far_plane;
    float unused;
};

[[vk::binding(0, 0)]] StructuredBuffer<uint> ring ENGINE_REGISTER(t0, space0);
[[vk::binding(1, 0)]] StructuredBuffer<uint> indices ENGINE_REGISTER(t1, space0);
[[vk::binding(2, 0)]] StructuredBuffer<Look> look_buf ENGINE_REGISTER(t2, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

static const uint kPositionX = 0;
static const uint kVelocityX = 3;
static const uint kAge = 6;
static const uint kLifetime = 7;
static const uint kInvLifetime = 8;
static const uint kSize = 9;
static const uint kRotation = 10;
static const uint kColourR = 12;
static const uint kFlags = 17;

float Load(uint array, uint slot) { return asfloat(ring[array * push.stride + slot]); }

float CurveEval(Curve16 curve, float t_in) {
    if (curve.count == 0) {
        return 1.0f;
    }
    uint n = curve.count > 16 ? 16 : curve.count;
    float t = t_in;
    if (isnan(t) || t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    if (t <= curve.t[0]) {
        return curve.v[0];
    }
    for (uint i = 1; i < n; ++i) {
        if (t <= curve.t[i]) {
            const float u = (t - curve.t[i - 1]) / (curve.t[i] - curve.t[i - 1]);
            return curve.v[i - 1] + (curve.v[i] - curve.v[i - 1]) * u;
        }
    }
    return curve.v[n - 1];
}

float4 GradientEval(Gradient8 g, float t_in) {
    if (g.count == 0) {
        return float4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    uint n = g.count > 8 ? 8 : g.count;
    float t = t_in;
    if (isnan(t) || t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    if (t <= g.t[0]) {
        return float4(g.r[0], g.g[0], g.b[0], g.a[0]);
    }
    for (uint i = 1; i < n; ++i) {
        if (t <= g.t[i]) {
            const float u = (t - g.t[i - 1]) / (g.t[i] - g.t[i - 1]);
            return float4(g.r[i - 1] + (g.r[i] - g.r[i - 1]) * u, g.g[i - 1] + (g.g[i] - g.g[i - 1]) * u,
                          g.b[i - 1] + (g.b[i] - g.b[i - 1]) * u, g.a[i - 1] + (g.a[i] - g.a[i - 1]) * u);
        }
    }
    return float4(g.r[n - 1], g.g[n - 1], g.b[n - 1], g.a[n - 1]);
}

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
    float4 position : SV_Position;
};

// The frame of a flipbook at an age: first, second and the weight of the second (particles::FlipbookAt).
void Flipbook(Style s, float t_in, out uint first, out uint second, out float mixw) {
    const uint frames = s.columns * s.rows;
    const uint total = frames * s.cycles;
    float t = t_in;
    if (isnan(t) || t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    const float x = t * float(total);
    uint i = uint(x);
    if (i > total - 1) {
        i = total - 1;
    }
    first = i % frames;
    second = (i + 1 < total ? i + 1 : i) % frames;
    mixw = (s.blend != 0 && i + 1 < total) ? x - float(i) : 0.0f;
}

float2 FrameUv(Style s, uint frame, float2 uv) {
    const uint col = frame % s.columns;
    const uint row = frame / s.columns;
    return float2((float(col) + uv.x) / float(s.columns), (float(row) + uv.y) / float(s.rows));
}

[shader("vertex")]
VertexOutput main(VertexInput input) {
    VertexOutput output;
    output.colour = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.position = float4(2.0f, 2.0f, 2.0f, 1.0f);  // outside the view: the degenerate quad
    const bool sorted = (push.mode & 256u) != 0;
    const uint index = sorted ? indices[input.instance] : push.window_first + input.instance;
    const uint slot = index % push.capacity;
    const float age = Load(kAge, slot);
    const float lifetime = Load(kLifetime, slot);
    if ((ring[kFlags * push.stride + slot] & 1u) != 0 || !(age < lifetime)) {
        return output;
    }
    const float t = age * Load(kInvLifetime, slot);
    Look look = look_buf[0];
    const float width = Load(kSize, slot) * CurveEval(look.size, t);
    const float height = width * CurveEval(look.size_y, t);
    const float4 g = GradientEval(look.colour, t);
    const Style style = look.style;
    const float3 tint = float3(style.tint_r, style.tint_g, style.tint_b) * style.intensity;
    const float3 rgb = float3(Load(kColourR, slot) * g.r, Load(kColourR + 1, slot) * g.g, Load(kColourR + 2, slot) * g.b) * tint;
    const float a = Load(kColourR + 3, slot) * g.a * CurveEval(look.alpha, t);

    // The two triangles of the quad: (0 1 2) and (0 2 3) over the corners below.
    const float2 kCorner[6] = {float2(-0.5f, -0.5f), float2(0.5f, -0.5f), float2(0.5f, 0.5f),
                               float2(-0.5f, -0.5f), float2(0.5f, 0.5f),  float2(-0.5f, 0.5f)};
    const float2 corner = kCorner[input.vertex];
    float2 c = corner * float2(width, height);
    const float3 position = float3(Load(kPositionX, slot), Load(kPositionX + 1, slot), Load(kPositionX + 2, slot));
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
    output.position = ENGINE_CLIP(mul(push.view_projection, float4(world, 1.0f)));
    const float2 uv = float2(corner.x + 0.5f, 0.5f - corner.y);
    uint f0;
    uint f1;
    float mixw;
    Flipbook(style, t, f0, f1, mixw);
    const float2 uv0 = FrameUv(style, f0, uv);
    const float2 uv1 = FrameUv(style, f1, uv);
    const uint blend = push.mode & 255u;
    // Premultiplied colour fades with the alpha factors too (its start colour already holds the start alpha).
    const float fade = g.a * CurveEval(look.alpha, t);
    output.colour = blend == 1u ? float4(rgb * a, a) : (blend == 2u ? float4(rgb * fade, a) : float4(rgb, a));
    output.uv = float4(uv0, uv1);
    output.soft = float4(mixw, style.soft_distance, output.position.w, float(blend));
    return output;
}
