#include "particles/particle_look.h"

#include "lang/scalar.h"

namespace vse::particles
{

namespace
{

bool LookIn(f32 v, f32 lo, f32 hi)
{
    return IsFinite(v) && v >= lo && v <= hi;
}

}  // namespace

Status LookDesc::Validate() const
{
    if (flipbook.columns < 1 || flipbook.columns > kMaxFlipbookSide || flipbook.rows < 1 ||
        flipbook.rows > kMaxFlipbookSide || flipbook.cycles < 1 || flipbook.cycles > 64 ||
        static_cast<u32>(alignment) > static_cast<u32>(ParticleAlignment::Velocity) ||
        !LookIn(soft_distance, 0.0f, 1000.0f) || !LookIn(stretch, 0.0f, 1000.0f) ||
        !LookIn(stretch_limit, 1.0f, 1000.0f) || !LookIn(tint.x, 0.0f, 1000.0f) || !LookIn(tint.y, 0.0f, 1000.0f) ||
        !LookIn(tint.z, 0.0f, 1000.0f) || !LookIn(intensity, 0.0f, 1000.0f) || !(tint.x * intensity <= 60000.0f) ||
        !(tint.y * intensity <= 60000.0f) || !(tint.z * intensity <= 60000.0f) ||
        !LookIn(trail_tail_width, 0.0f, 1000.0f) || !LookIn(trail_tail_alpha, 0.0f, 1.0f))
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

FlipbookFrames FlipbookAt(const FlipbookDesc& flipbook, f32 t_in)
{
    FlipbookFrames out;
    const u32 columns = flipbook.columns < 1 ? 1 : flipbook.columns;
    const u32 rows = flipbook.rows < 1 ? 1 : flipbook.rows;
    const u32 frames = columns * rows;
    const u32 total = frames * (flipbook.cycles < 1 ? 1 : flipbook.cycles);
    f32 t = t_in;
    if (IsNaN(t) || t < 0.0f)
    {
        t = 0.0f;
    }
    else if (t > 1.0f)
    {
        t = 1.0f;
    }
    const f32 x = t * static_cast<f32>(total);
    u32 i = static_cast<u32>(x);
    if (i > total - 1)
    {
        i = total - 1;
    }
    out.first = i % frames;
    out.second = (i + 1 < total ? i + 1 : i) % frames;
    out.mix = flipbook.blend && i + 1 < total ? x - static_cast<f32>(i) : 0.0f;
    return out;
}

}  // namespace vse::particles
