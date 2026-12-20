// particle.frag: the colour the vertex shader made, as it is (the blend mode's scaling is done there).
//
// Interface
//   fragment input location 0: float4 colour
//   no descriptors, no push constants

#include "target_common.slang"

struct FragmentInput {
    [[vk::location(0)]] float4 colour : TEXCOORD0;
    float4 position : SV_Position;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 colour : SV_Target0;
};

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    FragmentOutput output;
    output.colour = input.colour;
    return output;
}
