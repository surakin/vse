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
//   corner of the quad (-.5..+.5), turned by the particle's rotation about the view axis, placed with the camera's right
//   and up vectors at the particle's position.
// Output colour by blend mode (push `mode & 255`): 0 alpha: (rgb, a); 1 additive: (rgb * a, a); 2 premultiplied:
// (rgb * fade, a), fade being the gradient alpha times the alpha curve.
// The CPU twin is particles::EvaluateLook (the look) and ParticleCorner in particle_pass.cpp (the corner).
//
// Interface
//   set 0, binding 0: storage buffer (read-only) { uint words[] }   the particle ring (GpuParticleArray layout)
//   set 0, binding 1: storage buffer (read-only) { uint indices[] } the sorted spawn indices (read when mode bit 8 is set)
//   set 0, binding 2: storage buffer (read-only) { Look look }      the emitter's look block at the bound offset
//   push constants (112 bytes, vertex stage): view_projection, right, up, stride, capacity, window_first, mode
//   vertex output location 0: float4 colour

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

struct Look {
    Curve16 size;
    Curve16 size_y;
    Curve16 alpha;
    Gradient8 colour;
};

struct Push {
    float4x4 view_projection;
    float4 right;
    float4 up;
    uint stride;
    uint capacity;
    uint window_first;
    uint mode;
};

[[vk::binding(0, 0)]] StructuredBuffer<uint> ring ENGINE_REGISTER(t0, space0);
[[vk::binding(1, 0)]] StructuredBuffer<uint> indices ENGINE_REGISTER(t1, space0);
[[vk::binding(2, 0)]] StructuredBuffer<Look> look_buf ENGINE_REGISTER(t2, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

static const uint kPositionX = 0;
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
    float4 position : SV_Position;
};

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
    const float3 rgb = float3(Load(kColourR, slot) * g.r, Load(kColourR + 1, slot) * g.g, Load(kColourR + 2, slot) * g.b);
    const float a = Load(kColourR + 3, slot) * g.a * CurveEval(look.alpha, t);

    // The two triangles of the quad: (0 1 2) and (0 2 3) over the corners below.
    const float2 kCorner[6] = {float2(-0.5f, -0.5f), float2(0.5f, -0.5f), float2(0.5f, 0.5f),
                               float2(-0.5f, -0.5f), float2(0.5f, 0.5f),  float2(-0.5f, 0.5f)};
    const float2 c = kCorner[input.vertex] * float2(width, height);
    const float rot = Load(kRotation, slot);
    const float cs = cos(rot);
    const float sn = sin(rot);
    const float2 r = float2(c.x * cs - c.y * sn, c.x * sn + c.y * cs);
    const float3 position = float3(Load(kPositionX, slot), Load(kPositionX + 1, slot), Load(kPositionX + 2, slot));
    const float3 world = position + push.right.xyz * r.x + push.up.xyz * r.y;
    output.position = ENGINE_CLIP(mul(push.view_projection, float4(world, 1.0f)));
    const uint blend = push.mode & 255u;
    // Premultiplied colour fades with the alpha factors too (its start colour already holds the start alpha).
    const float fade = g.a * CurveEval(look.alpha, t);
    output.colour = blend == 1u ? float4(rgb * a, a) : (blend == 2u ? float4(rgb * fade, a) : float4(rgb, a));
    return output;
}
