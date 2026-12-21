// particle_trail.vert: one ribbon per particle through the positions it had. Draw non-indexed with 6 vertices per
// sample (segment) and one instance per entry of the window; there is no vertex buffer.
//
// Nodes of a ribbon, newest first: node 0 is the particle, node n the n-th newest sample of its trail (a sample that was
// taken this very step is the particle itself and is left out). A node beyond what exists is the last one that does, so
// its segment has no area. Segment s runs from node s to node s + 1.
//
//   width = size0 * size(t) * lerp(1, tail_width, node / points), turned to face the camera about the ribbon's direction
//   colour = the particle's, its alpha (premultiplied: the whole colour) times lerp(1, tail_alpha, node / points)
//   uv = (0..1 across, node / points along) inside the flipbook frame of the particle's age
// The alignment, the stretch and the rotation do not apply. Interface and output as particle.vert.

#include "target_common.slang"
#include "particle_common.slang"

struct VertexInput {
    uint vertex : ENGINE_VERTEX_ID;
#ifdef ENGINE_OBJECT_INDEX_STREAM
    uint instance : SV_InstanceID;
#else
    uint instance : SV_VulkanInstanceID;
#endif
};

struct VertexOutput {
    [[vk::location(0)]] float4 colour : TEXCOORD0;
    [[vk::location(1)]] float4 uv : TEXCOORD1;
    [[vk::location(2)]] float4 soft : TEXCOORD2;
    float4 position : SV_Position;
};

float3 Sample(Style style, uint slot, uint k) {
    const uint at = kTrailFirst + 3 * (k % style.trail_points);
    return float3(Load(at, slot), Load(at + 1, slot), Load(at + 2, slot));
}

// The position of a node; `newest` is the number of the newest sample that is not the particle itself, `last` the
// highest node that exists. With a full ring the oldest node slides towards the next one by `slide` (the share of a
// stride since the last sample), so the ribbon keeps its length instead of jumping when the oldest sample is replaced.
float3 LocalNode(Style style, uint slot, uint node, uint newest, uint last, float slide) {
    const uint n = node > last ? last : node;
    if (n == 0) {
        return float3(Load(kPositionX, slot), Load(kPositionX + 1, slot), Load(kPositionX + 2, slot));
    }
    const float3 at = Sample(style, slot, newest - (n - 1));
    if (n == last && slide > 0.0f) {
        return lerp(at, Sample(style, slot, newest - (n - 1) + 1), slide);
    }
    return at;
}

// The same in the world (a local-space emitter's positions are relative to its place).
float3 Node(Style style, uint slot, uint node, uint newest, uint last, float slide) {
    return LocalNode(style, slot, node, newest, last, slide) + float3(style.origin_x, style.origin_y, style.origin_z);
}

[shader("vertex")]
VertexOutput main(VertexInput input) {
    VertexOutput output;
    output.colour = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.position = float4(2.0f, 2.0f, 2.0f, 1.0f);  // outside the view: no area
    output.uv = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.soft = float4(0.0f, 0.0f, 0.0f, 0.0f);
    const uint slot = ParticleSlot(input.instance);
    Look look = look_buf[0];
    const Style style = look.style;
    if (ParticleDead(slot) || style.trail_points == 0) {
        return output;
    }
    const uint ticks = ring[kTrailTicks * push.stride + slot];
    const uint stride = max(style.trail_stride, 1u);
    const uint dup = ticks % stride == 0 ? 1u : 0u;
    // Samples 0 .. ticks / stride were taken; the ring keeps the newest `trail_points` of them.
    const uint taken = ticks / stride + 1;
    const uint kept = taken < style.trail_points ? taken : style.trail_points;
    const uint last = kept - dup;
    if (last == 0) {
        return output;
    }
    const uint newest = ticks / stride - dup;
    const float slide = taken >= style.trail_points ? float(ticks % stride) / float(stride) : 0.0f;

    // The two triangles of a segment: x is the side, y the end (0 the newer node, 1 the older).
    const float2 kCorner[6] = {float2(-0.5f, 0.0f), float2(0.5f, 0.0f), float2(0.5f, 1.0f),
                               float2(-0.5f, 0.0f), float2(0.5f, 1.0f), float2(-0.5f, 1.0f)};
    const float2 corner = kCorner[input.vertex % 6];
    const uint segment = input.vertex / 6;
    const float3 from = Node(style, slot, segment, newest, last, slide);
    const float3 to = Node(style, slot, segment + 1, newest, last, slide);
    if (all(from == to)) {
        return output;  // no length (a stuck particle, or past the last node): its turned ends would give it an area
    }
    const uint node = segment + uint(corner.y);
    const uint n = node > last ? last : node;
    const float3 here = Node(style, slot, n, newest, last, slide);
    const float3 newer = Node(style, slot, n == 0 ? 0 : n - 1, newest, last, slide);
    const float3 older = Node(style, slot, n + 1, newest, last, slide);
    const float3 eye = float3(push.right.w, push.up.w, push.eye_z);
    float3 side = cross(newer - older, eye - here);
    const float length2 = dot(side, side);
    side = length2 > 1.0e-12f ? side / sqrt(length2) : push.right.xyz;

    const float t = Load(kAge, slot) * Load(kInvLifetime, slot);
    const float along = float(n) / float(style.trail_points);
    const float width = Load(kSize, slot) * CurveEval(look.size, t) * lerp(1.0f, style.trail_tail_width, along);
    const float3 world = here + side * (corner.x * width);
    output.position = ENGINE_CLIP(mul(push.view_projection, float4(world, 1.0f)));
    const float2 uv = float2(corner.x + 0.5f, along);
    uint f0;
    uint f1;
    float mixw;
    Flipbook(style, t, f0, f1, mixw);
    float4 colour = ParticleColour(look, slot, t);
    const float fade = lerp(1.0f, style.trail_tail_alpha, along);
    if ((push.mode & 255u) == 2u) {
        colour *= fade;  // premultiplied: the colour fades with the alpha
    } else if ((push.mode & 255u) == 1u) {
        colour = float4(colour.rgb * fade, colour.a * fade);  // additive: rgb already holds the alpha
    } else {
        colour.a *= fade;
    }
    output.colour = colour;
    output.uv = float4(FrameUv(style, f0, uv), FrameUv(style, f1, uv));
    output.soft = float4(mixw, style.soft_distance, output.position.w, float(push.mode & 255u));
    return output;
}
