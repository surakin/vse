#include "particles_render/gpu_look_params.h"

#include "log/assert.h"

namespace vse::particles_render
{

namespace
{

void CopyCurve(const particles::Curve& in, GpuSimCurve* out)
{
    *out = GpuSimCurve();
    out->count = in.count;
    for (u32 i = 0; i < in.count && i < 16; ++i)
    {
        out->t[i] = in.points[i].t;
        out->value[i] = in.points[i].value;
    }
}

}  // namespace

void MakeGpuLookParams(const particles::EmitterDesc& desc, const particles::LookDesc& look, GpuLookParams* out)
{
    ENGINE_ASSERT(out != nullptr, "MakeGpuLookParams: null output");
    *out = GpuLookParams();
    CopyCurve(desc.size_over_life, &out->size);
    CopyCurve(desc.size_y_over_life, &out->size_y);
    CopyCurve(desc.alpha_over_life, &out->alpha);
    GpuLookStyle& s = out->style;
    s.columns = look.flipbook.columns;
    s.rows = look.flipbook.rows;
    s.cycles = look.flipbook.cycles;
    s.blend = look.flipbook.blend ? 1u : 0u;
    s.soft_distance = look.soft_distance;
    s.alignment = static_cast<u32>(look.alignment);
    s.stretch = look.stretch;
    s.stretch_limit = look.stretch_limit;
    s.tint[0] = look.tint.x;
    s.tint[1] = look.tint.y;
    s.tint[2] = look.tint.z;
    s.intensity = look.intensity;
    s.trail_tail_width = look.trail_tail_width;
    s.trail_tail_alpha = look.trail_tail_alpha;
    const particles::Gradient& g = desc.colour_over_life;
    out->colour.count = g.count;
    for (u32 i = 0; i < g.count && i < 8; ++i)
    {
        out->colour.t[i] = g.stops[i].t;
        out->colour.r[i] = g.stops[i].colour.r;
        out->colour.g[i] = g.stops[i].colour.g;
        out->colour.b[i] = g.stops[i].colour.b;
        out->colour.a[i] = g.stops[i].colour.a;
    }
}

}  // namespace vse::particles_render
