// Spike shader (not repo code): modes 0 spawn, 1 step, 2 step + atomic append of deaths, 3 rng dump.
struct Push { uint n; uint mode; uint seed; uint stream; float dt; float gravity; float drag; uint pad; };
[[vk::binding(0, 0)]] RWStructuredBuffer<float4> pv;   // xyz position, w age
[[vk::binding(1, 0)]] RWStructuredBuffer<float4> vl;   // xyz velocity, w lifetime
[[vk::binding(2, 0)]] RWStructuredBuffer<uint> aux;    // [0] counter, then dead list / rng dump
[[vk::push_constant]] ConstantBuffer<Push> pc;

uint Hash(uint seed, uint idx, uint stream) {
    uint x = seed ^ (idx * 0x9E3779B1u) ^ (stream * 0x85EBCA6Bu);
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float Unit(uint seed, uint idx, uint stream) { return float(Hash(seed, idx, stream) >> 8) * (1.0 / 16777216.0); }

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= pc.n) { return; }
    if (pc.mode == 3) { aux[i] = Hash(pc.seed, i, pc.stream); return; }
    if (pc.mode == 0) {
        float3 p = float3(Unit(pc.seed, i, 0) - 0.5, 0.0, Unit(pc.seed, i, 1) - 0.5);
        float3 v = float3((Unit(pc.seed, i, 2) - 0.5) * 4.0, 5.0 + Unit(pc.seed, i, 3) * 5.0, (Unit(pc.seed, i, 4) - 0.5) * 4.0);
        pv[i] = float4(p, 0.0);
        vl[i] = float4(v, 1000.0 + Unit(pc.seed, i, 5) * 2.0);
        return;
    }
    float4 a = pv[i]; float4 b = vl[i];
    if (a.w >= b.w) { return; }
#ifdef PRECISE
    precise float3 v = b.xyz;
    v.y = v.y - pc.gravity * pc.dt;
    precise float k = 1.0 - pc.drag * pc.dt;
    v = v * k;
    precise float3 p = a.xyz + v * pc.dt;
#else
    float3 v = b.xyz;
    v.y = v.y - pc.gravity * pc.dt;
    float k = 1.0 - pc.drag * pc.dt;
    v = v * k;
    float3 p = a.xyz + v * pc.dt;
#endif
    float age = a.w + pc.dt;
    pv[i] = float4(p, age);
    vl[i] = float4(v, b.w);
    if (pc.mode == 2 && (i & 3u) == 0u) {
        uint slot;
        InterlockedAdd(aux[0], 1u, slot);
        if (slot < pc.n) { aux[1 + slot] = i; }
    }
}
