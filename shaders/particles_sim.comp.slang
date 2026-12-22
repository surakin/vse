// particles_sim.comp: one fixed step of one emitter: ages and moves the particles of the window and makes the step's new
// ones. It is the CPU reference (engine/particles/particle_cpu.cpp, particle_shape.cpp, particle_force.cpp) written
// again: the same operations in the same order, so that with the shader minted without fused multiply-adds (-fp-mode
// precise) the `+ - *` results are the CPU's bits. Square roots and divisions agree within a few ULP.
//
// Interface
//   local size 64 x 1 x 1; dispatch ceil(window_count / 64) groups
//   set 0, binding 0: storage buffer { uint words[] }, the ring: array k starts at word k * stride (the order of
//                     GpuParticleArray in engine/particles_render/gpu_particle_buffer.h)
//   set 0, binding 1: storage buffer (read-only) { SimParams }, the description in GpuSimParams' layout
//   push constants: the SpawnRecord (12 words), then stride, the stepper's gravity, the emitter's position and velocity

#include "target_common.slang"  // ENGINE_REGISTER

struct Curve16 {
    uint count;
    float t[16];
    float v[16];
};

struct Force {
    uint kind;
    float vx, vy, vz;
    float ox, oy, oz;
    float strength;
    float quadratic;
    float radius;
    float rate;
    float frequency;
};

struct SimParams {
    uint seed;
    uint world_space;
    uint shape_kind;
    uint surface_only;
    float life_min, life_max;
    float speed_min, speed_max;
    float size_min, size_max;
    float rot_min, rot_max;
    float spin_min, spin_max;
    float cmin_r, cmin_g, cmin_b, cmin_a;
    float cmax_r, cmax_g, cmax_b, cmax_a;
    float ex, ey, ez;
    float radius;
    float angle;
    float arc;
    float spread;
    float inherit;
    uint force_count;
    Force forces[8];
    Curve16 speed_curve;
    Curve16 rotation_curve;
    // The three solid arrays hold kGpuMaxSolids (8) of each kind (engine/particles_render/gpu_sim_params.h).
    uint collide;
    uint response;
    float restitution;
    float friction;
    float col_radius;
    float loss;
    uint plane_count;
    uint sphere_count;
    uint box_count;
    float planes[32];
    float spheres[32];
    float boxes[48];
    uint terrain;
    float t_ox, t_oy, t_oz;
    float t_cell;
    float t_inv_cell;
    uint t_sx;
    uint t_sz;
    float t_min;
    float t_span;
    uint depth;
    float depth_thickness;
};

// The camera of the depth image (set 1): the matrices are column-major, as renderer::Mat4 lays them out.
struct DepthView {
    float vp[16];
    float ivp[16];
    float cam_x, cam_y, cam_z;
    float fwd_x, fwd_y, fwd_z;
    float width, height;
    float pad0, pad1;
};

struct Record {
    uint first_index;
    uint count;
    uint capacity;
    uint seed_unused;
    float start_time;
    float dt;
    uint window_first_index;
    uint window_count;
    uint step;
    uint steps_per_second;
    uint trail_points;
    uint trail_stride;
};

struct V3 {
    float x, y, z;
};

struct Push {
    Record rec;
    uint stride;
#ifdef ENGINE_TARGET_D3D12
    float gravity_x, gravity_y, gravity_z;
#else
    V3 gravity;
#endif
#ifdef ENGINE_TARGET_D3D12
    float epos_x, epos_y, epos_z;
#else
    V3 epos;
#endif
#ifdef ENGINE_TARGET_D3D12
    float evel_x, evel_y, evel_z;
#else
    V3 evel;
#endif
    // What the dispatch does (engine/particles_render/gpu_particle_simulator.cpp): 0 a step, 1 a step that notes its
    // events, 2 empties the event list, 3 sizes a child's spawn, 4 spawns it (indirect), 5 empties a child's ring.
    uint mode;
    uint link_kind;  // 0 deaths, 1 collisions
    uint link_count;
    float probability;
    float inherit_part;
    uint inherit_colour;
};

[[vk::binding(0, 0)]] RWStructuredBuffer<uint> ring ENGINE_REGISTER(u0, space0);
[[vk::binding(1, 0)]] StructuredBuffer<SimParams> params_buf ENGINE_REGISTER(t1, space0);
[[vk::binding(2, 0)]] Texture2D<float> terrain_tex ENGINE_REGISTER(t2, space0);
// The event list of an emitter with links: an 8-word header (deaths, collisions, the spawn's total and base, the
// capacity), then `capacity` records of 10 words (position, velocity, colour) for each of the two kinds.
[[vk::binding(3, 0)]] RWStructuredBuffer<uint> own_events ENGINE_REGISTER(u3, space0);
[[vk::binding(4, 0)]] RWStructuredBuffer<uint> parent_events ENGINE_REGISTER(u4, space0);
// A child's indirect arguments (3 words) and the running count of the particles its parent's events asked for.
[[vk::binding(5, 0)]] RWStructuredBuffer<uint> args ENGINE_REGISTER(u5, space0);
[[vk::binding(0, 1)]] Texture2D<float> depth_tex ENGINE_REGISTER(t0, space1);
[[vk::binding(1, 1)]] StructuredBuffer<DepthView> depth_view ENGINE_REGISTER(t1, space1);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

// The vectors of the push block. A D3D12 constant buffer starts a struct on 16 bytes, so its build declares the
// scalars: every field then sits where the SPIR-V build (and the CPU) has it.
#ifdef ENGINE_TARGET_D3D12
#define PUSH_GRAVITY float3(push.gravity_x, push.gravity_y, push.gravity_z)
#define PUSH_EPOS float3(push.epos_x, push.epos_y, push.epos_z)
#define PUSH_EVEL float3(push.evel_x, push.evel_y, push.evel_z)
#else
#define PUSH_GRAVITY float3(push.gravity.x, push.gravity.y, push.gravity.z)
#define PUSH_EPOS float3(push.epos.x, push.epos.y, push.epos.z)
#define PUSH_EVEL float3(push.evel.x, push.evel.y, push.evel.z)
#endif

static const uint kPositionX = 0;
static const uint kPositionY = 1;
static const uint kPositionZ = 2;
static const uint kVelocityX = 3;
static const uint kVelocityY = 4;
static const uint kVelocityZ = 5;
static const uint kAge = 6;
static const uint kLifetime = 7;
static const uint kInvLifetime = 8;
static const uint kSize = 9;
static const uint kRotation = 10;
static const uint kAngularVelocity = 11;
static const uint kColourR = 12;
static const uint kColourG = 13;
static const uint kColourB = 14;
static const uint kColourA = 15;
static const uint kSpawnIndex = 16;
static const uint kFlags = 17;
static const uint kTrailTicks = 18;
static const uint kTrailFirst = 19;

static const uint kDead = 1;
static const uint kStuck = 2;

static const float kTurnPerRadian = 0.15915494f;
static const float kEpsilon = 1.0e-6f;
static const float kCoordLimit = 1.0e6f;

static const float kSine[129] = {
    0.0f, 0.012271538376808167f, 0.024541229009628296f, 0.03680722415447235f,
    0.049067676067352295f, 0.06132073700428009f, 0.0735645666718483f, 0.08579730987548828f,
    0.0980171412229538f, 0.11022220551967621f, 0.12241067737340927f, 0.13458070158958435f,
    0.1467304676771164f, 0.15885815024375916f, 0.1709618866443634f, 0.18303988873958588f,
    0.19509032368659973f, 0.20711137354373932f, 0.21910123527050018f, 0.23105810582637787f,
    0.24298018217086792f, 0.2548656463623047f, 0.2667127549648285f, 0.2785196900367737f,
    0.290284663438797f, 0.30200594663619995f, 0.3136817514896393f, 0.32531028985977173f,
    0.3368898630142212f, 0.3484186828136444f, 0.3598950505256653f, 0.37131720781326294f,
    0.3826834261417389f, 0.39399203658103943f, 0.40524131059646606f, 0.4164295494556427f,
    0.4275550842285156f, 0.43861624598503113f, 0.4496113359928131f, 0.46053871512413025f,
    0.4713967442512512f, 0.4821837842464447f, 0.49289819598197937f, 0.5035383701324463f,
    0.5141027569770813f, 0.5245896577835083f, 0.5349976420402527f, 0.545324981212616f,
    0.5555702447891235f, 0.5657318234443665f, 0.5758081674575806f, 0.5857978463172913f,
    0.5956993103027344f, 0.6055110692977905f, 0.6152315735816956f, 0.6248595118522644f,
    0.6343932747840881f, 0.6438315510749817f, 0.6531728506088257f, 0.6624158024787903f,
    0.6715589761734009f, 0.6806010007858276f, 0.6895405650138855f, 0.6983762383460999f,
    0.7071067690849304f, 0.7157308459281921f, 0.7242470979690552f, 0.7326542735099792f,
    0.7409511208534241f, 0.7491363883018494f, 0.7572088241577148f, 0.765167236328125f,
    0.7730104327201843f, 0.7807372212409973f, 0.7883464097976685f, 0.7958369255065918f,
    0.803207516670227f, 0.810457170009613f, 0.8175848126411438f, 0.8245893120765686f,
    0.8314695954322815f, 0.8382247090339661f, 0.8448535799980164f, 0.8513551950454712f,
    0.8577286005020142f, 0.8639728426933289f, 0.8700869679450989f, 0.8760700821876526f,
    0.8819212913513184f, 0.8876396417617798f, 0.89322429895401f, 0.898674488067627f,
    0.903989315032959f, 0.909168004989624f, 0.91420978307724f, 0.9191138744354248f,
    0.9238795042037964f, 0.928506076335907f, 0.9329928159713745f, 0.9373390078544617f,
    0.9415440559387207f, 0.9456073045730591f, 0.949528157711029f, 0.9533060193061829f,
    0.9569403529167175f, 0.9604305028915405f, 0.9637760519981384f, 0.9669764637947083f,
    0.9700312614440918f, 0.9729399681091309f, 0.9757021069526672f, 0.978317379951477f,
    0.9807852506637573f, 0.983105480670929f, 0.9852776527404785f, 0.9873014092445374f,
    0.9891765117645264f, 0.9909026622772217f, 0.9924795627593994f, 0.9939069747924805f,
    0.9951847195625305f, 0.9963126182556152f, 0.9972904324531555f, 0.9981181025505066f,
    0.9987954497337341f, 0.9993223547935486f, 0.99969881772995f, 0.9999247193336487f,
    1.0f
};

float Load(uint array, uint slot) { return asfloat(ring[array * push.stride + slot]); }
void Store(uint array, uint slot, float v) { ring[array * push.stride + slot] = asuint(v); }

uint Mix(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

uint RandomU32(uint seed, uint index, uint stream) {
    return Mix(Mix(seed) ^ (index * 0x9E3779B1u) ^ (stream * 0x85EBCA6Bu));
}

float RandomUnit(uint seed, uint index, uint stream) {
    return float(RandomU32(seed, index, stream) >> 8) * (1.0f / 16777216.0f);
}

float RandomRange(uint seed, uint index, uint stream, float lo, float hi) {
    return lo + (hi - lo) * RandomUnit(seed, index, stream);
}

void SinCosTurn(float turn, out float sine, out float cosine) {
    float t = turn;
    if (!(t > -1.0e6f && t < 1.0e6f)) {
        t = 0.0f;
    }
    t = t - float(int(t));
    if (t < 0.0f) {
        t = t + 1.0f;
    }
    if (t >= 1.0f) {
        t = 0.0f;
    }
    const float x = t * 4.0f;
    uint quadrant = uint(x);
    if (quadrant > 3) {
        quadrant = 3;
    }
    const float along = (x - float(quadrant)) * 128.0f;
    uint i = uint(along);
    if (i >= 128) {
        i = 127;
    }
    const float w = along - float(i);
    const float s = kSine[i] * (1.0f - w) + kSine[i + 1] * w;
    const float c = kSine[128 - i] * (1.0f - w) + kSine[128 - i - 1] * w;
    if (quadrant == 0) {
        sine = s;
        cosine = c;
    } else if (quadrant == 1) {
        sine = c;
        cosine = -s;
    } else if (quadrant == 2) {
        sine = -s;
        cosine = -c;
    } else {
        sine = -c;
        cosine = s;
    }
}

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

// The CPU's own comparisons (a NaN picks the second operand), not the intrinsics', unspecified NaN handling.
float PMin(float a, float b) { return a < b ? a : b; }
float PMax(float a, float b) { return a > b ? a : b; }

bool IsFin(float v) { return !isnan(v) && !isinf(v); }

float Fade(float t) { return t * t * (3.0f - 2.0f * t); }

float Lattice(uint seed, uint field, int x, int y, int z) {
    const uint point = uint(x) * 73856093u ^ uint(y) * 19349663u ^ uint(z) * 83492791u;
    return float(RandomU32(seed, point, field) >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

float CoordClamp(float v) { return (v > -kCoordLimit && v < kCoordLimit) ? v : 0.0f; }

float ValueNoise(uint seed, uint field, float x_in, float y_in, float z_in) {
    const float x = CoordClamp(x_in);
    const float y = CoordClamp(y_in);
    const float z = CoordClamp(z_in);
    const float fx = floor(x);
    const float fy = floor(y);
    const float fz = floor(z);
    const int ix = int(fx);
    const int iy = int(fy);
    const int iz = int(fz);
    const float u = Fade(x - fx);
    const float v = Fade(y - fy);
    const float w = Fade(z - fz);
    const float c000 = Lattice(seed, field, ix, iy, iz);
    const float c100 = Lattice(seed, field, ix + 1, iy, iz);
    const float c010 = Lattice(seed, field, ix, iy + 1, iz);
    const float c110 = Lattice(seed, field, ix + 1, iy + 1, iz);
    const float c001 = Lattice(seed, field, ix, iy, iz + 1);
    const float c101 = Lattice(seed, field, ix + 1, iy, iz + 1);
    const float c011 = Lattice(seed, field, ix, iy + 1, iz + 1);
    const float c111 = Lattice(seed, field, ix + 1, iy + 1, iz + 1);
    const float x00 = c000 + (c100 - c000) * u;
    const float x10 = c010 + (c110 - c010) * u;
    const float x01 = c001 + (c101 - c001) * u;
    const float x11 = c011 + (c111 - c011) * u;
    const float y0 = x00 + (x10 - x00) * v;
    const float y1 = x01 + (x11 - x01) * v;
    return y0 + (y1 - y0) * w;
}

float3 CurlNoise(uint seed, float x, float y, float z) {
    const float h = 0.125f;
    const float inv = 1.0f / (2.0f * h);
    const float dz1_dy = (ValueNoise(seed, 2, x, y + h, z) - ValueNoise(seed, 2, x, y - h, z)) * inv;
    const float dy1_dz = (ValueNoise(seed, 1, x, y, z + h) - ValueNoise(seed, 1, x, y, z - h)) * inv;
    const float dx_dz = (ValueNoise(seed, 0, x, y, z + h) - ValueNoise(seed, 0, x, y, z - h)) * inv;
    const float dz_dx = (ValueNoise(seed, 2, x + h, y, z) - ValueNoise(seed, 2, x - h, y, z)) * inv;
    const float dy_dx = (ValueNoise(seed, 1, x + h, y, z) - ValueNoise(seed, 1, x - h, y, z)) * inv;
    const float dx_dy = (ValueNoise(seed, 0, x, y + h, z) - ValueNoise(seed, 0, x, y - h, z)) * inv;
    return float3(dz1_dy - dy1_dz, dx_dz - dz_dx, dy_dx - dx_dy);
}

// The CPU's Vec3 operations, written out so that no dot or cross instruction decides the rounding.
float Dot3(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float3 Cross3(float3 a, float3 b) {
    return float3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

// Where a new particle appears and which way it goes (ShapeKind::Surface is not simulated on the GPU).
void SampleShape(SimParams p, uint index, out float3 position, out float3 direction) {
    const uint seed = p.seed;
    const float a = RandomUnit(seed, index, 9);
    const float b = RandomUnit(seed, index, 10);
    const float c = RandomUnit(seed, index, 11);
    const float d = RandomUnit(seed, index, 12);
    const float e = RandomUnit(seed, index, 13);
    position = float3(0.0f, 0.0f, 0.0f);
    direction = float3(0.0f, 1.0f, 0.0f);  // ShapeSample's default: up
    float s = 0.0f;
    float co = 0.0f;
    const bool surface_only = p.surface_only != 0;
    if (p.shape_kind == 1 || p.shape_kind == 2) {
        const float y = p.shape_kind == 1 ? 2.0f * a - 1.0f : a;
        const float ring = sqrt(1.0f - y * y);
        SinCosTurn(b, s, co);
        direction = float3(ring * co, y, ring * s);
        float r = c > d ? c : d;
        r = r > e ? r : e;
        const float radius = surface_only ? p.radius : p.radius * r;
        position = float3(direction.x * radius, direction.y * radius, direction.z * radius);
    } else if (p.shape_kind == 3) {
        if (!surface_only) {
            position = float3((2.0f * a - 1.0f) * p.ex, (2.0f * b - 1.0f) * p.ey, (2.0f * c - 1.0f) * p.ez);
        } else {
            const float ax = p.ey * p.ez;
            const float ay = p.ex * p.ez;
            const float az = p.ex * p.ey;
            const float pick = c * (ax + ay + az);
            const float side = d < 0.5f ? -1.0f : 1.0f;
            if (pick < ax) {
                position = float3(side * p.ex, (2.0f * a - 1.0f) * p.ey, (2.0f * b - 1.0f) * p.ez);
            } else if (pick < ax + ay) {
                position = float3((2.0f * a - 1.0f) * p.ex, side * p.ey, (2.0f * b - 1.0f) * p.ez);
            } else {
                position = float3((2.0f * a - 1.0f) * p.ex, (2.0f * b - 1.0f) * p.ey, side * p.ez);
            }
        }
    } else if (p.shape_kind == 4) {
        SinCosTurn(a * p.arc * kTurnPerRadian, s, co);
        const float r = surface_only ? p.radius : p.radius * sqrt(b);
        position = float3(r * co, 0.0f, r * s);
    } else if (p.shape_kind == 5) {
        SinCosTurn(p.angle * kTurnPerRadian, s, co);
        const float cosine = 1.0f - a * (1.0f - co);
        const float sine = sqrt(1.0f - cosine * cosine);
        SinCosTurn(b, s, co);
        direction = float3(sine * co, cosine, sine * s);
        const float radius = surface_only ? p.radius : p.radius * c;
        position = float3(direction.x * radius, direction.y * radius, direction.z * radius);
    } else if (p.shape_kind == 6) {
        position = float3(surface_only ? (a < 0.5f ? -p.ex : p.ex) : (2.0f * a - 1.0f) * p.ex, 0.0f, 0.0f);
    }
    if (p.spread > 0.0f) {
        SinCosTurn(p.spread * kTurnPerRadian, s, co);
        const float cosine = 1.0f - RandomUnit(seed, index, 14) * (1.0f - co);
        const float sine = sqrt(1.0f - cosine * cosine);
        const float3 dir = direction;
        const float3 helper = (dir.y < 0.999f && dir.y > -0.999f) ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
        const float3 cross = Cross3(helper, dir);
        const float length = sqrt(Dot3(cross, cross));
        const float3 t1 = float3(cross.x / length, cross.y / length, cross.z / length);
        const float3 t2 = Cross3(dir, t1);
        SinCosTurn(RandomUnit(seed, index, 15), s, co);
        direction = float3(dir.x * cosine + (t1.x * co + t2.x * s) * sine, dir.y * cosine + (t1.y * co + t2.y * s) * sine,
                           dir.z * cosine + (t1.z * co + t2.z * s) * sine);
    }
}

// Remembers where a particle is as sample k of its trail (the CPU's ParticleTrailSample).
void TrailSample(uint slot, uint k) {
    const uint at = kTrailFirst + 3 * (k % push.rec.trail_points);
    Store(at, slot, Load(kPositionX, slot));
    Store(at + 1, slot, Load(kPositionY, slot));
    Store(at + 2, slot, Load(kPositionZ, slot));
}

// One more step of a living particle's trail: a sample on each multiple of the stride.
void TrailStep(uint slot) {
    if (push.rec.trail_points == 0 || (ring[kFlags * push.stride + slot] & kDead) != 0) {
        return;
    }
    const uint ticks = ring[kTrailTicks * push.stride + slot] + 1;
    ring[kTrailTicks * push.stride + slot] = ticks;
    if (ticks % push.rec.trail_stride == 0) {
        TrailSample(slot, ticks / push.rec.trail_stride);
    }
}

void Spawn(SimParams p, uint slot, uint index, float3 origin, float3 inherited) {
    const uint seed = p.seed;
    const float life = RandomRange(seed, index, 0, p.life_min, p.life_max);
    const float speed = RandomRange(seed, index, 1, p.speed_min, p.speed_max);
    float3 position;
    float3 direction;
    SampleShape(p, index, position, direction);
    Store(kPositionX, slot, origin.x + position.x);
    Store(kPositionY, slot, origin.y + position.y);
    Store(kPositionZ, slot, origin.z + position.z);
    Store(kVelocityX, slot, direction.x * speed + inherited.x);
    Store(kVelocityY, slot, direction.y * speed + inherited.y);
    Store(kVelocityZ, slot, direction.z * speed + inherited.z);
    Store(kAge, slot, 0.0f);
    Store(kLifetime, slot, life);
    Store(kInvLifetime, slot, 1.0f / life);
    Store(kSize, slot, RandomRange(seed, index, 2, p.size_min, p.size_max));
    Store(kRotation, slot, RandomRange(seed, index, 3, p.rot_min, p.rot_max));
    Store(kAngularVelocity, slot, RandomRange(seed, index, 4, p.spin_min, p.spin_max));
    Store(kColourR, slot, RandomRange(seed, index, 5, p.cmin_r, p.cmax_r));
    Store(kColourG, slot, RandomRange(seed, index, 6, p.cmin_g, p.cmax_g));
    Store(kColourB, slot, RandomRange(seed, index, 7, p.cmin_b, p.cmax_b));
    Store(kColourA, slot, RandomRange(seed, index, 8, p.cmin_a, p.cmax_a));
    ring[kSpawnIndex * push.stride + slot] = index;
    ring[kFlags * push.stride + slot] = 0;
    if (push.rec.trail_points != 0) {
        ring[kTrailTicks * push.stride + slot] = 0;
        TrailSample(slot, 0);
    }
}

void ApplyForce(Force f, uint seed, float dt, float time, float3 offset, uint slot, inout float3 pos, inout float3 vel) {
    const float3 centre = float3(f.ox + offset.x, f.oy + offset.y, f.oz + offset.z);
    if (f.kind == 0) {
        vel.x += f.vx * f.strength * dt;
        vel.y += f.vy * f.strength * dt;
        vel.z += f.vz * f.strength * dt;
    } else if (f.kind == 1) {
        const float linear = f.strength * dt;
        const float quadratic = f.quadratic * dt;
        float k = linear;
        if (quadratic > 0.0f) {
            k += quadratic * sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
        }
        const float keep = PMin(1.0f, PMax(0.0f, 1.0f - k));
        vel.x *= keep;
        vel.y *= keep;
        vel.z *= keep;
    } else if (f.kind == 2) {
        float sine = 0.0f;
        float cosine = 0.0f;
        SinCosTurn(time * f.frequency, sine, cosine);
        const float gust = 1.0f + f.rate * sine;
        const float wx = f.vx * gust;
        const float wy = f.vy * gust;
        const float wz = f.vz * gust;
        const float k = PMin(1.0f, PMax(0.0f, f.strength * dt));
        vel.x += (wx - vel.x) * k;
        vel.y += (wy - vel.y) * k;
        vel.z += (wz - vel.z) * k;
    } else if (f.kind == 3) {
        const float r2 = f.radius * f.radius;
        const float gain = f.strength * dt;
        const float dx = centre.x - pos.x;
        const float dy = centre.y - pos.y;
        const float dz = centre.z - pos.z;
        const float d2 = dx * dx + dy * dy + dz * dz + kEpsilon;
        const float scale = gain * (r2 / (r2 + d2)) / sqrt(d2);
        vel.x += dx * scale;
        vel.y += dy * scale;
        vel.z += dz * scale;
    } else if (f.kind == 5) {
        const float gain = f.strength * dt;
        const float inv_radius = 1.0f / f.radius;
        const float dx = pos.x - centre.x;
        const float dy = pos.y - centre.y;
        const float dz = pos.z - centre.z;
        const float length = sqrt(dx * dx + dy * dy + dz * dz + kEpsilon);
        const float fall = PMax(0.0f, 1.0f - length * inv_radius);
        const float scale = gain * fall / length;
        vel.x += dx * scale;
        vel.y += dy * scale;
        vel.z += dz * scale;
    } else if (f.kind == 4) {
        const float axis_length = sqrt(f.vx * f.vx + f.vy * f.vy + f.vz * f.vz);
        const float ax = f.vx / axis_length;
        const float ay = f.vy / axis_length;
        const float az = f.vz / axis_length;
        const float r2 = f.radius * f.radius;
        const float k = PMin(1.0f, f.rate * dt);
        const float rx = pos.x - centre.x;
        const float ry = pos.y - centre.y;
        const float rz = pos.z - centre.z;
        const float along = rx * ax + ry * ay + rz * az;
        const float qx = rx - ax * along;
        const float qy = ry - ay * along;
        const float qz = rz - az * along;
        const float q2 = qx * qx + qy * qy + qz * qz + kEpsilon;
        const float inv = 1.0f / sqrt(q2);
        const float tx = (ay * qz - az * qy) * inv;
        const float ty = (az * qx - ax * qz) * inv;
        const float tz = (ax * qy - ay * qx) * inv;
        const float speed_along = vel.x * ax + vel.y * ay + vel.z * az;
        const float target = f.strength * (r2 / (r2 + q2));
        vel.x += (tx * target - (vel.x - ax * speed_along)) * k;
        vel.y += (ty * target - (vel.y - ay * speed_along)) * k;
        vel.z += (tz * target - (vel.z - az * speed_along)) * k;
    } else if (f.kind == 6) {
        const float sx = f.vx * time;
        const float sy = f.vy * time;
        const float sz = f.vz * time;
        const float gain = f.strength * dt;
        const float3 curl = CurlNoise(seed, pos.x * f.frequency + sx, pos.y * f.frequency + sy, pos.z * f.frequency + sz);
        vel.x += curl.x * gain;
        vel.y += curl.y * gain;
        vel.z += curl.z * gain;
    }
}

// ---- Collision with the analytic set: the CPU's AnalyticCollision::Raycast and ParticleCollide, step for step.

struct Hit {
    bool hit;
    bool inside;
    float fraction;
    float3 point;
    float3 normal;
};

Hit NoHit() {
    Hit h;
    h.hit = false;
    h.inside = false;
    h.fraction = 0.0f;
    h.point = float3(0.0f, 0.0f, 0.0f);
    h.normal = float3(0.0f, 1.0f, 0.0f);
    return h;
}

Hit InsideHit(float3 at, float3 normal) {
    Hit h = NoHit();
    h.hit = true;
    h.inside = true;
    h.point = at;
    h.normal = normal;
    return h;
}

void Keep(inout Hit best, Hit other) {
    if (other.hit && (!best.hit || other.fraction < best.fraction)) {
        best = other;
    }
}

Hit RaycastSet(SimParams p, float3 a, float3 d) {
    Hit best = NoHit();
    for (uint i = 0; i < p.plane_count; ++i) {
        const float3 n = float3(p.planes[i * 4], p.planes[i * 4 + 1], p.planes[i * 4 + 2]);
        const float off = p.planes[i * 4 + 3];
        const float da = Dot3(n, a) - off;
        const float db = da + Dot3(n, d);
        Hit h = NoHit();
        if (da < 0.0f) {
            h = InsideHit(a, n);
        } else if (db < 0.0f) {
            const float f = da / (da - db);
            h.hit = true;
            h.fraction = f;
            h.point = float3(a.x + d.x * f, a.y + d.y * f, a.z + d.z * f);
            h.normal = n;
        }
        Keep(best, h);
    }
    for (uint i = 0; i < p.sphere_count; ++i) {
        const float3 centre = float3(p.spheres[i * 4], p.spheres[i * 4 + 1], p.spheres[i * 4 + 2]);
        const float radius = p.spheres[i * 4 + 3];
        const float3 m = float3(a.x - centre.x, a.y - centre.y, a.z - centre.z);
        const float c = Dot3(m, m) - radius * radius;
        Hit h = NoHit();
        if (c < 0.0f) {
            const float l = sqrt(Dot3(m, m));
            h = InsideHit(a, l > 1.0e-9f ? float3(m.x / l, m.y / l, m.z / l) : float3(0.0f, 1.0f, 0.0f));
        } else {
            const float qa = Dot3(d, d);
            const float b = Dot3(m, d);
            if (qa > 0.0f && b < 0.0f) {
                const float disc = b * b - qa * c;
                if (disc >= 0.0f) {
                    const float f = (-b - sqrt(disc)) / qa;
                    if (f >= 0.0f && f <= 1.0f) {
                        h.hit = true;
                        h.fraction = f;
                        h.point = float3(a.x + d.x * f, a.y + d.y * f, a.z + d.z * f);
                        h.normal = float3((h.point.x - centre.x) / radius, (h.point.y - centre.y) / radius,
                                          (h.point.z - centre.z) / radius);
                    }
                }
            }
        }
        Keep(best, h);
    }
    for (uint i = 0; i < p.box_count; ++i) {
        float lo[3];
        float hi[3];
        float o[3] = {a.x, a.y, a.z};
        float dir[3] = {d.x, d.y, d.z};
        for (uint k = 0; k < 3; ++k) {
            lo[k] = p.boxes[i * 6 + k] - p.boxes[i * 6 + 3 + k];
            hi[k] = p.boxes[i * 6 + k] + p.boxes[i * 6 + 3 + k];
        }
        bool inside = true;
        for (uint k = 0; k < 3; ++k) {
            inside = inside && o[k] > lo[k] && o[k] < hi[k];
        }
        Hit h = NoHit();
        if (inside) {
            float bestd = 3.4e38f;
            float3 n = float3(0.0f, 1.0f, 0.0f);
            for (uint k = 0; k < 3; ++k) {
                const float dl = o[k] - lo[k];
                const float dh = hi[k] - o[k];
                float axis[3] = {0.0f, 0.0f, 0.0f};
                if (dl < bestd) {
                    bestd = dl;
                    axis[k] = -1.0f;
                    n = float3(axis[0], axis[1], axis[2]);
                }
                if (dh < bestd) {
                    bestd = dh;
                    axis[k] = 1.0f;
                    n = float3(axis[0], axis[1], axis[2]);
                }
            }
            h = InsideHit(a, n);
        } else {
            float t_enter = 0.0f;
            float t_exit = 1.0f;
            uint enter_axis = 3;
            float enter_sign = 0.0f;
            bool miss = false;
            for (uint k = 0; k < 3 && !miss; ++k) {
                if (dir[k] == 0.0f) {
                    miss = o[k] <= lo[k] || o[k] >= hi[k];
                    continue;
                }
                const float inv = 1.0f / dir[k];
                float t0 = (lo[k] - o[k]) * inv;
                float t1 = (hi[k] - o[k]) * inv;
                float sign = -1.0f;
                if (t0 > t1) {
                    const float swap = t0;
                    t0 = t1;
                    t1 = swap;
                    sign = 1.0f;
                }
                if (t0 > t_enter || (enter_axis == 3 && t0 >= t_enter)) {
                    t_enter = t0;
                    enter_axis = k;
                    enter_sign = sign;
                }
                if (t1 < t_exit) {
                    t_exit = t1;
                }
                miss = t_enter > t_exit;
            }
            if (!miss && enter_axis < 3) {
                float axis[3] = {0.0f, 0.0f, 0.0f};
                axis[enter_axis] = enter_sign;
                h.hit = true;
                h.fraction = t_enter;
                h.point = float3(a.x + d.x * t_enter, a.y + d.y * t_enter, a.z + d.z * t_enter);
                h.normal = float3(axis[0], axis[1], axis[2]);
            }
        }
        Keep(best, h);
    }
    return best;
}


// ---- The height field of the World mode: TerrainCollision::HeightAt and Raycast (engine/particles_render/terrain_collision.cpp).

float TerrainTexel(uint x, uint z) {
    return terrain_tex.Load(int3(int(x), int(z), 0));
}

// The height at a point; `inside` says whether the point is on the map.
float TerrainHeight(SimParams p, float x, float z, out bool inside) {
    inside = false;
    const float u = (x - p.t_ox) * p.t_inv_cell;
    const float w = (z - p.t_oz) * p.t_inv_cell;
    if (!(u >= 0.0f && w >= 0.0f && u <= float(p.t_sx - 1) && w <= float(p.t_sz - 1))) {
        return 0.0f;
    }
    inside = true;
    uint i = uint(floor(u));
    if (i > p.t_sx - 2) {
        i = p.t_sx - 2;
    }
    uint j = uint(floor(w));
    if (j > p.t_sz - 2) {
        j = p.t_sz - 2;
    }
    const float fu = u - float(i);
    const float fw = w - float(j);
    const float h00 = TerrainTexel(i, j);
    const float h10 = TerrainTexel(i + 1, j);
    const float h01 = TerrainTexel(i, j + 1);
    const float h11 = TerrainTexel(i + 1, j + 1);
    const float a = h00 + (h10 - h00) * fu;
    const float b = h01 + (h11 - h01) * fu;
    const float h = a + (b - a) * fw;
    return p.t_oy + p.t_min + h * p.t_span;
}

float TerrainHeightClamped(SimParams p, float x, float z) {
    const float max_x = p.t_ox + float(p.t_sx - 1) * p.t_cell;
    const float max_z = p.t_oz + float(p.t_sz - 1) * p.t_cell;
    const float cx = x < p.t_ox ? p.t_ox : (x > max_x ? max_x : x);
    const float cz = z < p.t_oz ? p.t_oz : (z > max_z ? max_z : z);
    bool inside;
    return TerrainHeight(p, cx, cz, inside);
}

Hit RaycastTerrain(SimParams p, float3 a, float3 b) {
    Hit h = NoHit();
    bool in_a;
    bool in_b;
    const float ha = TerrainHeight(p, a.x, a.z, in_a);
    const float hb = TerrainHeight(p, b.x, b.z, in_b);
    if (!in_a || !in_b) {
        return h;
    }
    const float d0 = a.y - ha;
    const float d1 = b.y - hb;
    if (d0 < 0.0f) {
        return InsideHit(a, float3(0.0f, 1.0f, 0.0f));
    }
    if (!(d1 < 0.0f)) {
        return h;
    }
    const float t = d0 / (d0 - d1);
    const float px = a.x + (b.x - a.x) * t;
    const float py = a.y + (b.y - a.y) * t;
    const float pz = a.z + (b.z - a.z) * t;
    const float nx = TerrainHeightClamped(p, px - p.t_cell, pz) - TerrainHeightClamped(p, px + p.t_cell, pz);
    const float nz = TerrainHeightClamped(p, px, pz - p.t_cell) - TerrainHeightClamped(p, px, pz + p.t_cell);
    const float ny = 2.0f * p.t_cell;
    const float len = sqrt(nx * nx + ny * ny + nz * nz);
    h.hit = true;
    h.fraction = t;
    h.point = float3(px, py, pz);
    h.normal = float3(nx / len, ny / len, nz / len);
    return h;
}


// ---- The depth-buffer collider: the previous frame's depth image, read where the particle is now (set 1).

float3 DepthWorld(DepthView v, int px, int py) {
    const float d = depth_tex.Load(int3(px, py, 0));
    const float sx = (float(px) + 0.5f) / v.width * 2.0f - 1.0f;
    const float sy = 1.0f - (float(py) + 0.5f) / v.height * 2.0f;
    float4 c = float4(sx, sy, d, 1.0f);
    float4 w;
    w.x = v.ivp[0] * c.x + v.ivp[4] * c.y + v.ivp[8] * c.z + v.ivp[12] * c.w;
    w.y = v.ivp[1] * c.x + v.ivp[5] * c.y + v.ivp[9] * c.z + v.ivp[13] * c.w;
    w.z = v.ivp[2] * c.x + v.ivp[6] * c.y + v.ivp[10] * c.z + v.ivp[14] * c.w;
    w.w = v.ivp[3] * c.x + v.ivp[7] * c.y + v.ivp[11] * c.z + v.ivp[15] * c.w;
    return float3(w.x / w.w, w.y / w.w, w.z / w.w);
}

// A particle that ended a step just behind the surface the camera saw there, by less than the thickness, hit it:
// the point is the surface point, the normal comes from the depth of the neighbouring pixels, facing the camera.
Hit RaycastDepth(SimParams p, float3 a, float3 b) {
    Hit h = NoHit();
    const DepthView v = depth_view[0];
    const float cw = v.vp[3] * b.x + v.vp[7] * b.y + v.vp[11] * b.z + v.vp[15];
    if (!(cw > 1.0e-6f)) {
        return h;
    }
    const float cx = (v.vp[0] * b.x + v.vp[4] * b.y + v.vp[8] * b.z + v.vp[12]) / cw;
    const float cy = (v.vp[1] * b.x + v.vp[5] * b.y + v.vp[9] * b.z + v.vp[13]) / cw;
    const float cz = (v.vp[2] * b.x + v.vp[6] * b.y + v.vp[10] * b.z + v.vp[14]) / cw;
    if (!(cx > -1.0f && cx < 1.0f && cy > -1.0f && cy < 1.0f && cz > 0.0f && cz < 1.0f)) {
        return h;
    }
    const int w1 = int(v.width) - 1;
    const int h1 = int(v.height) - 1;
    const int px = clamp(int(floor((cx * 0.5f + 0.5f) * v.width)), 0, w1);
    const int py = clamp(int(floor((0.5f - cy * 0.5f) * v.height)), 0, h1);
    if (depth_tex.Load(int3(px, py, 0)) >= 1.0f) {
        return h;  // sky: nothing there
    }
    const float3 s = DepthWorld(v, px, py);
    const float3 f = float3(v.fwd_x, v.fwd_y, v.fwd_z);
    const float3 cam = float3(v.cam_x, v.cam_y, v.cam_z);
    const float behind = dot(b - cam, f) - dot(s - cam, f);
    if (!(behind > 0.0f && behind < p.depth_thickness)) {
        return h;
    }
    const float3 sx0 = DepthWorld(v, max(px - 1, 0), py);
    const float3 sx1 = DepthWorld(v, min(px + 1, w1), py);
    const float3 sy0 = DepthWorld(v, px, max(py - 1, 0));
    const float3 sy1 = DepthWorld(v, px, min(py + 1, h1));
    float3 n = cross(sx1 - sx0, sy0 - sy1);
    const float len = sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (!(len > 1.0e-12f)) {
        return h;
    }
    n = float3(n.x / len, n.y / len, n.z / len);
    if (dot(n, cam - s) < 0.0f) {
        n = float3(-n.x, -n.y, -n.z);
    }
    h.hit = true;
    h.fraction = 1.0f;
    h.point = s;
    h.normal = n;
    return h;
}

bool HitValid(Hit h) {
    const float n2 = h.normal.x * h.normal.x + h.normal.y * h.normal.y + h.normal.z * h.normal.z;
    return IsFin(h.fraction) && h.fraction >= 0.0f && h.fraction <= 1.0f && IsFin(h.point.x) && IsFin(h.point.y) &&
           IsFin(h.point.z) && IsFin(n2) && n2 >= 0.25f && n2 <= 4.0f;
}

// What a hit does to the particle: the age it costs, then kill, stick or bounce (the CPU's ParticleCollide).
// Appends one record to the kind's list; the list takes one per particle and step, so it never overflows in a run that
// follows the rules, and a record past it is dropped.
void Emit(uint kind, float3 at, uint slot) {
    uint n;
    InterlockedAdd(own_events[kind], 1, n);
    if (n >= push.rec.capacity) {
        return;
    }
    const uint base = 8 + (kind * push.rec.capacity + n) * 10;
    own_events[base + 0] = asuint(at.x);
    own_events[base + 1] = asuint(at.y);
    own_events[base + 2] = asuint(at.z);
    own_events[base + 3] = ring[kVelocityX * push.stride + slot];
    own_events[base + 4] = ring[kVelocityY * push.stride + slot];
    own_events[base + 5] = ring[kVelocityZ * push.stride + slot];
    own_events[base + 6] = ring[kColourR * push.stride + slot];
    own_events[base + 7] = ring[kColourG * push.stride + slot];
    own_events[base + 8] = ring[kColourB * push.stride + slot];
    own_events[base + 9] = ring[kColourA * push.stride + slot];
}

void ApplyHit(SimParams p, uint slot, Hit h) {
    if (push.mode == 1u) {
        const float3 here = float3(Load(kPositionX, slot), Load(kPositionY, slot), Load(kPositionZ, slot));
        Emit(1, h.inside ? here : float3(h.point.x, h.point.y, h.point.z), slot);
    }
    const float lifetime = Load(kLifetime, slot);
    const float age = Load(kAge, slot) + p.loss * lifetime;
    Store(kAge, slot, age);
    uint flags = ring[kFlags * push.stride + slot];
    if (h.inside || p.response == 0 || age >= lifetime) {
        ring[kFlags * push.stride + slot] = flags | kDead;
        return;
    }
    const float nl = sqrt(h.normal.x * h.normal.x + h.normal.y * h.normal.y + h.normal.z * h.normal.z);
    const float nx = h.normal.x / nl;
    const float ny = h.normal.y / nl;
    const float nz = h.normal.z / nl;
    const float skin = p.col_radius + 1.0e-4f;
    Store(kPositionX, slot, h.point.x + nx * skin);
    Store(kPositionY, slot, h.point.y + ny * skin);
    Store(kPositionZ, slot, h.point.z + nz * skin);
    if (p.response == 2) {
        Store(kVelocityX, slot, 0.0f);
        Store(kVelocityY, slot, 0.0f);
        Store(kVelocityZ, slot, 0.0f);
        ring[kFlags * push.stride + slot] = flags | kStuck;
        return;
    }
    const float vx = Load(kVelocityX, slot);
    const float vy = Load(kVelocityY, slot);
    const float vz = Load(kVelocityZ, slot);
    const float vn = vx * nx + vy * ny + vz * nz;
    if (vn < 0.0f) {
        const float keep = 1.0f - p.friction;
        const float tx = vx - nx * vn;
        const float ty = vy - ny * vn;
        const float tz = vz - nz * vn;
        const float away = -vn * p.restitution;
        Store(kVelocityX, slot, tx * keep + nx * away);
        Store(kVelocityY, slot, ty * keep + ny * away);
        Store(kVelocityZ, slot, tz * keep + nz * away);
    }
}

// The segment a particle moved along, lengthened by its radius, against the set; then the response.
void Collide(SimParams p, uint slot, float3 o, float3 n_pos) {
    const float dx = n_pos.x - o.x;
    const float dy = n_pos.y - o.y;
    const float dz = n_pos.z - o.z;
    const float length = sqrt(dx * dx + dy * dy + dz * dz);
    if (!(length > 1.0e-9f) || !IsFin(length) || !IsFin(o.x) || !IsFin(o.y) || !IsFin(o.z)) {
        return;  // it did not move, or the segment is not a number: nothing to hit (the CPU's CollisionFinite)
    }
    const float extend = p.col_radius / length;
    const float3 to = float3(n_pos.x + dx * extend, n_pos.y + dy * extend, n_pos.z + dz * extend);
    const Hit a = RaycastSet(p, o, float3(to.x - o.x, to.y - o.y, to.z - o.z));
    Hit w = NoHit();
    if (p.terrain != 0) {
        w = RaycastTerrain(p, o, to);
    }
    Hit dh = NoHit();
    if (p.depth != 0) {
        dh = RaycastDepth(p, o, to);
    }
    if (!a.hit && !w.hit && !dh.hit) {
        return;
    }
    // The CPU's ParticleHitValid: an answer that is not a number or has no sensible normal kills the particle; the
    // nearer of the two answers wins, the set's on a tie.
    const bool a_ok = a.hit && HitValid(a);
    const bool w_ok = w.hit && HitValid(w);
    if ((a.hit && !a_ok) || (w.hit && !w_ok)) {
        ring[kFlags * push.stride + slot] = ring[kFlags * push.stride + slot] | kDead;
        return;
    }
    if (!a.hit && !w.hit) {
        ApplyHit(p, slot, dh);  // the depth image is the last resort: a solid or the terrain wins
        return;
    }
    ApplyHit(p, slot, (a_ok && (!w_ok || a.fraction <= w.fraction)) ? a : w);
}

void Update(SimParams p, uint slot) {
    uint flags = ring[kFlags * push.stride + slot];
    if ((flags & kDead) != 0) {
        return;
    }
    const float dt = push.rec.dt;
    const float age = Load(kAge, slot) + dt;
    Store(kAge, slot, age);
    if (age >= Load(kLifetime, slot)) {
        ring[kFlags * push.stride + slot] = flags | kDead;
        return;
    }
    if ((flags & kStuck) != 0) {
        return;
    }
    float3 vel = float3(Load(kVelocityX, slot), Load(kVelocityY, slot), Load(kVelocityZ, slot));
    float3 pos = float3(Load(kPositionX, slot), Load(kPositionY, slot), Load(kPositionZ, slot));
    vel.x += PUSH_GRAVITY.x * dt;
    vel.y += PUSH_GRAVITY.y * dt;
    vel.z += PUSH_GRAVITY.z * dt;
    const float time = float(push.rec.step) * dt;
    const float3 offset = p.world_space != 0 ? PUSH_EPOS : float3(0.0f, 0.0f, 0.0f);
    for (uint k = 0; k < p.force_count; ++k) {
        ApplyForce(p.forces[k], p.seed, dt, time, offset, slot, pos, vel);
    }
    const float t = age * Load(kInvLifetime, slot);
    const float factor = p.speed_curve.count == 0 ? 1.0f : CurveEval(p.speed_curve, t);
    const float spin_factor = p.rotation_curve.count == 0 ? 1.0f : CurveEval(p.rotation_curve, t);
    const float3 moved = float3(pos.x + vel.x * factor * dt, pos.y + vel.y * factor * dt, pos.z + vel.z * factor * dt);
    Store(kPositionX, slot, moved.x);
    Store(kPositionY, slot, moved.y);
    Store(kPositionZ, slot, moved.z);
    Store(kVelocityX, slot, vel.x);
    Store(kVelocityY, slot, vel.y);
    Store(kVelocityZ, slot, vel.z);
    Store(kRotation, slot, Load(kRotation, slot) + Load(kAngularVelocity, slot) * spin_factor * dt);
    if (p.collide != 0) {
        Collide(p, slot, pos, moved);
    }
}

// Spawns the particle `i` of a child's share of its parent's events. The arithmetic of the CPU's trigger spawn.
void SpawnFromEvent(SimParams p, uint i) {
    const uint total = parent_events[2];
    if (i >= total) {
        return;
    }
    const uint parent_capacity = parent_events[4];
    const uint e = i / push.link_count;
    const uint base = 8 + (push.link_kind * parent_capacity + e) * 10;
    const uint index = parent_events[3] + i;
    const uint slot = index % push.rec.capacity;
    // A lost roll takes an index and no slot, as on the CPU: what lives in the slot stays (an unused slot is dead
    // already).
    if (RandomUnit(p.seed, index, 40) >= push.probability) {
        return;
    }
    // `epos` is the step from the parent's space to the child's.
    const float3 origin = float3(asfloat(parent_events[base + 0]) + PUSH_EPOS.x,
                                 asfloat(parent_events[base + 1]) + PUSH_EPOS.y,
                                 asfloat(parent_events[base + 2]) + PUSH_EPOS.z);
    const float3 inherited = float3(asfloat(parent_events[base + 3]) * push.inherit_part,
                                    asfloat(parent_events[base + 4]) * push.inherit_part,
                                    asfloat(parent_events[base + 5]) * push.inherit_part);
    Spawn(p, slot, index, origin, inherited);
    if (push.inherit_colour != 0) {
        ring[kColourR * push.stride + slot] = parent_events[base + 6];
        ring[kColourG * push.stride + slot] = parent_events[base + 7];
        ring[kColourB * push.stride + slot] = parent_events[base + 8];
        ring[kColourA * push.stride + slot] = parent_events[base + 9];
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (push.mode == 2u) {
        own_events[0] = 0;
        own_events[1] = 0;
        own_events[4] = push.rec.capacity;
        return;
    }
    if (push.mode == 3u) {
        // One thread: the running count is read and added to once, whatever the group size.
        if (id.x == 0) {
            uint count = parent_events[push.link_kind];
            if (count > parent_events[4]) {
                count = parent_events[4];
            }
            // No more than the ring holds: two particles of one dispatch never share a slot.
            uint total = count * push.link_count;
            if (total > push.rec.capacity) {
                total = push.rec.capacity;
            }
            parent_events[2] = total;
            parent_events[3] = args[3];
            args[0] = (total + 63) / 64;
            args[1] = 1;
            args[2] = 1;
            args[3] = args[3] + total;
        }
        return;
    }
    if (push.mode == 5u) {
        if (id.x == 0) {
            args[3] = 0;
        }
        if (id.x < push.rec.capacity) {
            ring[kFlags * push.stride + id.x] = kDead;
        }
        return;
    }
    SimParams p = params_buf[0];
    if (push.mode == 4u) {
        SpawnFromEvent(p, id.x);
        return;
    }
    if (id.x >= push.rec.window_count) {
        return;
    }
    const uint index = push.rec.window_first_index + id.x;
    const uint slot = index % push.rec.capacity;
    if (index - push.rec.first_index < push.rec.count) {
        const bool world = p.world_space != 0;
        const float3 origin = world ? PUSH_EPOS : float3(0.0f, 0.0f, 0.0f);
        const float3 inherited = world
                                     ? float3(PUSH_EVEL.x * p.inherit, PUSH_EVEL.y * p.inherit, PUSH_EVEL.z * p.inherit)
                                     : float3(0.0f, 0.0f, 0.0f);
        Spawn(p, slot, index, origin, inherited);
    } else {
        const bool alive = (ring[kFlags * push.stride + slot] & kDead) == 0;
        Update(p, slot);
        if (push.mode == 1u && alive && (ring[kFlags * push.stride + slot] & kDead) != 0) {
            Emit(0, float3(Load(kPositionX, slot), Load(kPositionY, slot), Load(kPositionZ, slot)), slot);
        }
        TrailStep(slot);
    }
}
