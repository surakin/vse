// particles_sort.comp: back-to-front order of one emitter's particles, by a bitonic sort of (key, spawn index) pairs.
// The keys are integers made from the particle's depth along the view direction in the CPU's operations
// (engine/particles/particle_sort.cpp), and the spawn index breaks ties, so the order equals the CPU's exactly.
//
// Interface
//   local size 64 x 1 x 1
//   set 0, binding 0: storage buffer (read-only) { uint words[] }  the particle ring (the layout of GpuParticleArray)
//   set 0, binding 1: storage buffer { uint keys[] }               sized to a power of two
//   set 0, binding 2: storage buffer { uint indices[] }            the spawn indices, sorted at the end
//   push constants: mode 0 makes the keys (one thread per padded entry), mode 1 runs one step of the sort (one thread
//                   per pair), with the stage k and the distance j

#include "target_common.slang"  // ENGINE_REGISTER

struct V3 {
    float x, y, z;
};

struct Push {
    uint mode;
    uint window_first_index;
    uint window_count;
    uint capacity;
    uint padded;
    uint k;
    uint j;
    uint stride;
    V3 eye;
    V3 forward;
};

[[vk::binding(0, 0)]] StructuredBuffer<uint> ring ENGINE_REGISTER(t0, space0);
[[vk::binding(1, 0)]] RWStructuredBuffer<uint> keys ENGINE_REGISTER(u1, space0);
[[vk::binding(2, 0)]] RWStructuredBuffer<uint> indices ENGINE_REGISTER(u2, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

static const uint kPositionX = 0;
static const uint kPositionY = 1;
static const uint kPositionZ = 2;
static const uint kFlags = 17;
static const uint kDead = 1;

float Load(uint array, uint slot) { return asfloat(ring[array * push.stride + slot]); }

uint KeyOfDepth(float depth) {
    if (isnan(depth) || isinf(depth)) {
        return 0xFFFFFFFEu;
    }
    const uint bits = depth == 0.0f ? 0u : asuint(depth);
    const uint ordered = (bits & 0x80000000u) != 0 ? ~bits : (bits | 0x80000000u);
    return ~ordered;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint t = id.x;
    if (push.mode == 0) {
        if (t >= push.padded) {
            return;
        }
        if (t >= push.window_count) {
            keys[t] = 0xFFFFFFFFu;
            indices[t] = 0xFFFFFFFFu;
            return;
        }
        const uint index = push.window_first_index + t;
        const uint slot = index % push.capacity;
        indices[t] = index;
        if ((ring[kFlags * push.stride + slot] & kDead) != 0) {
            keys[t] = 0xFFFFFFFFu;
            return;
        }
        const float depth = (Load(kPositionX, slot) - push.eye.x) * push.forward.x +
                            (Load(kPositionY, slot) - push.eye.y) * push.forward.y +
                            (Load(kPositionZ, slot) - push.eye.z) * push.forward.z;
        keys[t] = KeyOfDepth(depth);
        return;
    }
    if (t >= push.padded / 2) {
        return;
    }
    const uint i = 2 * t - (t & (push.j - 1));
    const uint l = i + push.j;
    const uint ka = keys[i];
    const uint kb = keys[l];
    const uint ia = indices[i];
    const uint ib = indices[l];
    const bool a_greater = ka > kb || (ka == kb && ia > ib);
    const bool ascending = (i & push.k) == 0;
    if (a_greater == ascending && (ka != kb || ia != ib)) {
        keys[i] = kb;
        keys[l] = ka;
        indices[i] = ib;
        indices[l] = ia;
    }
}
