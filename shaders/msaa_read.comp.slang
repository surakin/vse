// msaa_read.comp: copies the red of the four samples of pixel (0, 0) into a buffer.
// set 0, binding 0: storage buffer of 4 uints (red as 0..255); binding 1: a 4x texture.

#include "target_common.slang"  // ENGINE_REGISTER

[[vk::binding(0, 0)]] RWStructuredBuffer<uint> out_buf ENGINE_REGISTER(u0, space0);
[[vk::binding(1, 0)]] Texture2DMS<float4> source ENGINE_REGISTER(t1, space0);

[shader("compute")]
[numthreads(4, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    out_buf[id.x] = uint(ENGINE_LOAD_MS(source, int2(0, 0), int(id.x)).r * 255.0 + 0.5);
}
