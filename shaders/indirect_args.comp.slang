// indirect_args.comp: writes five words into a buffer, as the arguments of an indirect draw or dispatch. Used by the RHI
// indirect tests: a compute pass decides what the next command does.
//
// Interface
//   local size 1 x 1 x 1; dispatch one workgroup
//   set 0, binding 0: storage buffer { uint data[] }  (written: words 0 to 4)
//   push constants: uint a, b, c, d, e (20 bytes, compute stage)

#include "target_common.slang"  // ENGINE_REGISTER

struct Push {
    uint a;
    uint b;
    uint c;
    uint d;
    uint e;
};

[[vk::binding(0, 0)]] RWStructuredBuffer<uint> out_buf ENGINE_REGISTER(u0, space0);
[[vk::push_constant]] ConstantBuffer<Push> push ENGINE_REGISTER(b0, space15);

[shader("compute")]
[numthreads(1, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    out_buf[0] = push.a;
    out_buf[1] = push.b;
    out_buf[2] = push.c;
    out_buf[3] = push.d;
    out_buf[4] = push.e;
}
