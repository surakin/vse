// msaa_test.vert: a triangle that covers x < 0 and nothing else, for the multisampling tests.
struct VertexOutput {
    float4 position : SV_Position;
};

[shader("vertex")]
VertexOutput main(uint id : SV_VulkanVertexID) {
    static const float2 corners[3] = {float2(0.0, -3.0), float2(0.0, 3.0), float2(-6.0, 0.0)};
    VertexOutput output;
    output.position = float4(corners[id], 0.0, 1.0);
    return output;
}
