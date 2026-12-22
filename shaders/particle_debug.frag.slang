// particle_debug.frag: the debug view of the particle pass. Every quad adds a little colour wherever it is shaded, hidden
// by the scene or not, so that the sum shows how often a pixel was paid for (dim red through yellow to white), and draws
// its own outline. Drawn additively.
//
// Interface
//   fragment input location 1: float4 quad.xy quad.xy (particle_debug.vert)

struct FragmentInput {
#ifdef ENGINE_TARGET_D3D12
    // D3D12 links the stages by register: the vertex shader's first output has to be declared for uv to be the second.
    [[vk::location(0)]] float4 colour : TEXCOORD0;
#endif
    [[vk::location(1)]] float4 uv : TEXCOORD1;
};

struct FragmentOutput {
    [[vk::location(0)]] float4 colour : SV_Target0;
};

[shader("fragment")]
FragmentOutput main(FragmentInput input) {
    const float2 edge = min(input.uv.xy, 1.0f - input.uv.xy);
    const float near_edge = min(edge.x, edge.y);
    FragmentOutput output;
    output.colour = near_edge < fwidth(near_edge) ? float4(0.5f, 0.5f, 0.5f, 0.0f) : float4(0.1f, 0.03f, 0.01f, 0.0f);
    return output;
}
