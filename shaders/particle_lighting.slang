// particle_lighting.slang: the frame's lights as a lit particle's shaders read them. Included, never compiled on its own.
// The frame's lights as the pass wrote them (particles_render::ParticleLighting).
static const uint kParticlePointLights = 4;
struct PointLight {
    float4 position_radius;
    float4 radiance;
};
struct Lighting {
    float4 ambient;        // w: the number of point lights
    float4 sun_direction;  // from the surface to the light
    float4 sun_radiance;
    PointLight points[kParticlePointLights];
    // What the vertex shader compares against the frame's shadows.
    float4 forward;       // xyz: the camera's forward
    uint4 sun_views;      // x: the sun's first view; y: how many, 0 without its shadow
    uint4 point_views;    // each point light's first of six views, or kNoShadowViews
};
static const uint kNoShadowViews = 0xffffffffu;
[[vk::binding(6, 0)]] StructuredBuffer<Lighting> lighting_buf ENGINE_REGISTER(t6, space0);
