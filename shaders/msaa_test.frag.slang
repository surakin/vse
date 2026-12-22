// msaa_test.frag: each sample writes its own number, so that a reader sees that it ran once a sample.
// Output: location 0, red = (sample + 1) / 8.
struct FragmentOutput {
    float4 colour : SV_Target0;
};

[shader("fragment")]
FragmentOutput main(uint sample : SV_SampleIndex) {
    FragmentOutput output;
    output.colour = float4(float(sample + 1) / 8.0, 0.0, 0.0, 1.0);
    return output;
}
