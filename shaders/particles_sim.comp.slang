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
    uint reserved0;
    uint reserved1;
};

struct V3 {
    float x, y, z;
};

struct Push {
    Record rec;
    uint stride;
    V3 gravity;
    V3 epos;
    V3 evel;
};

[[vk::binding(0, 0)]] RWStructuredBuffer<uint> ring ENGINE_REGISTER(u0, space0);
[[vk::binding(1, 0)]] StructuredBuffer<SimParams> params_buf ENGINE_REGISTER(t1, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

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

void Spawn(SimParams p, uint slot, uint index) {
    const uint seed = p.seed;
    const float life = RandomRange(seed, index, 0, p.life_min, p.life_max);
    const float speed = RandomRange(seed, index, 1, p.speed_min, p.speed_max);
    float3 position;
    float3 direction;
    SampleShape(p, index, position, direction);
    const bool world = p.world_space != 0;
    const float3 origin = world ? float3(push.epos.x, push.epos.y, push.epos.z) : float3(0.0f, 0.0f, 0.0f);
    const float3 inherited = world ? float3(push.evel.x * p.inherit, push.evel.y * p.inherit, push.evel.z * p.inherit)
                                   : float3(0.0f, 0.0f, 0.0f);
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
    vel.x += push.gravity.x * dt;
    vel.y += push.gravity.y * dt;
    vel.z += push.gravity.z * dt;
    const float time = float(push.rec.step) * dt;
    const float3 offset = p.world_space != 0 ? float3(push.epos.x, push.epos.y, push.epos.z) : float3(0.0f, 0.0f, 0.0f);
    for (uint k = 0; k < p.force_count; ++k) {
        ApplyForce(p.forces[k], p.seed, dt, time, offset, slot, pos, vel);
    }
    const float t = age * Load(kInvLifetime, slot);
    const float factor = p.speed_curve.count == 0 ? 1.0f : CurveEval(p.speed_curve, t);
    const float spin_factor = p.rotation_curve.count == 0 ? 1.0f : CurveEval(p.rotation_curve, t);
    Store(kPositionX, slot, pos.x + vel.x * factor * dt);
    Store(kPositionY, slot, pos.y + vel.y * factor * dt);
    Store(kPositionZ, slot, pos.z + vel.z * factor * dt);
    Store(kVelocityX, slot, vel.x);
    Store(kVelocityY, slot, vel.y);
    Store(kVelocityZ, slot, vel.z);
    Store(kRotation, slot, Load(kRotation, slot) + Load(kAngularVelocity, slot) * spin_factor * dt);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= push.rec.window_count) {
        return;
    }
    const uint index = push.rec.window_first_index + id.x;
    const uint slot = index % push.rec.capacity;
    SimParams p = params_buf[0];
    if (index - push.rec.first_index < push.rec.count) {
        Spawn(p, slot, index);
    } else {
        Update(p, slot);
    }
}
