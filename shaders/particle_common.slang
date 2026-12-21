// particle_common.slang: what the particle vertex shaders share: the emitter's look block, the push constants, the
// particle ring's layout and the curve, gradient and flipbook evaluation. Included by particle.vert (billboards) and
// particle_mesh.vert (meshes); both feed particle.frag.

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
    uint trail_points;
    uint trail_stride;
    float trail_tail_width;
    float trail_tail_alpha;
    float origin_x, origin_y, origin_z;  // added to every position: a local-space emitter's place
    float origin_pad;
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
static const uint kTrailTicks = 18;
static const uint kTrailFirst = 19;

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

// The particle's slot in the ring for an instance of the draw (the sorted indices when mode bit 8 is set).
uint ParticleSlot(uint instance) {
    const bool sorted = (push.mode & 256u) != 0;
    const uint index = sorted ? indices[instance] : push.window_first + instance;
    return index % push.capacity;
}

// Whether the particle in a slot is dead (flag set or age >= lifetime).
bool ParticleDead(uint slot) {
    return (ring[kFlags * push.stride + slot] & 1u) != 0 || !(Load(kAge, slot) < Load(kLifetime, slot));
}

// The colour a vertex hands to particle.frag, by blend mode (push `mode & 255`): 0 alpha: (rgb, a); 1 additive:
// (rgb * a, a); 2 premultiplied: (rgb * fade, a), fade being the gradient alpha times the alpha curve.
float4 ParticleColour(Look look, uint slot, float t) {
    const float4 g = GradientEval(look.colour, t);
    const Style style = look.style;
    const float3 tint = float3(style.tint_r, style.tint_g, style.tint_b) * style.intensity;
    const float3 rgb = float3(Load(kColourR, slot) * g.r, Load(kColourR + 1, slot) * g.g, Load(kColourR + 2, slot) * g.b) * tint;
    const float a = Load(kColourR + 3, slot) * g.a * CurveEval(look.alpha, t);
    const uint blend = push.mode & 255u;
    // Premultiplied colour fades with the alpha factors too (its start colour already holds the start alpha).
    const float fade = g.a * CurveEval(look.alpha, t);
    return blend == 1u ? float4(rgb * a, a) : (blend == 2u ? float4(rgb * fade, a) : float4(rgb, a));
}
