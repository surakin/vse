#include "particles_render/terrain_collision.h"

#include "lang/scalar.h"
#include "log/assert.h"

namespace vse::particles_render
{

namespace
{

// The cell of a coordinate and the fraction inside it, as the shader does it.
void CellOf(f32 u, u32 samples, u32* index, f32* frac)
{
    f32 f = Floor(u);
    u32 i = static_cast<u32>(f);
    if (i > samples - 2)
    {
        i = samples - 2;
    }
    *index = i;
    *frac = u - static_cast<f32>(i);
}

}  // namespace

particles::Status TerrainCollision::Make(const renderer::GpuTexturePtr& height, u32 samples_x, u32 samples_z,
                                         f32 cell_size, f32 range_min, f32 range_max, const Vec3& origin)
{
    height_.Reset();
    texels_ = nullptr;
    collider_ = GpuTerrainCollider();
    if (!height || !height->Valid() || height->Desc().format != rhi::Format::R16_UNorm || samples_x < 2 ||
        samples_z < 2 || height->Desc().width != samples_x || height->Desc().height != samples_z ||
        !IsFinite(cell_size) || !(cell_size > 0.0f) || !IsFinite(range_min) || !IsFinite(range_max) ||
        !(range_max > range_min) || !IsFinite(origin.x) || !IsFinite(origin.y) || !IsFinite(origin.z))
    {
        return particles::Status::InvalidParam;
    }
    const byte* data = nullptr;
    u32 pitch = 0;
    if (!height->LevelTexels(0, 0, &data, &pitch))
    {
        return particles::Status::InvalidParam;
    }
    height_ = height;
    texels_ = data;
    row_bytes_ = pitch == 0 ? samples_x * 2 : pitch;
    collider_.origin[0] = origin.x;
    collider_.origin[1] = origin.y;
    collider_.origin[2] = origin.z;
    collider_.cell = cell_size;
    collider_.inv_cell = 1.0f / cell_size;
    collider_.samples_x = samples_x;
    collider_.samples_z = samples_z;
    collider_.range_min = range_min;
    collider_.range_span = range_max - range_min;
    return particles::Status::Ok;
}

particles::Status TerrainCollision::Make(const renderer::TerrainSource& source, const Vec3& origin)
{
    return Make(source.height, source.samples_x, source.samples_z, source.cell_size, source.range_min, source.range_max,
                origin);
}

f32 TerrainCollision::Texel(u32 x, u32 z) const
{
    const byte* p = texels_ + static_cast<usize>(z) * row_bytes_ + static_cast<usize>(x) * 2;
    const u32 v = static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8);
    return static_cast<f32>(v) / 65535.0f;
}

f32 TerrainCollision::HeightAt(f32 x, f32 z, bool* inside) const
{
    ENGINE_ASSERT(inside != nullptr, "TerrainCollision::HeightAt: null output");
    const GpuTerrainCollider& c = collider_;
    *inside = false;
    if (texels_ == nullptr)
    {
        return 0.0f;
    }
    const f32 u = (x - c.origin[0]) * c.inv_cell;
    const f32 w = (z - c.origin[2]) * c.inv_cell;
    if (!(u >= 0.0f && w >= 0.0f && u <= static_cast<f32>(c.samples_x - 1) && w <= static_cast<f32>(c.samples_z - 1)))
    {
        return 0.0f;
    }
    *inside = true;
    u32 i = 0;
    u32 j = 0;
    f32 fu = 0.0f;
    f32 fw = 0.0f;
    CellOf(u, c.samples_x, &i, &fu);
    CellOf(w, c.samples_z, &j, &fw);
    const f32 h00 = Texel(i, j);
    const f32 h10 = Texel(i + 1, j);
    const f32 h01 = Texel(i, j + 1);
    const f32 h11 = Texel(i + 1, j + 1);
    const f32 a = h00 + (h10 - h00) * fu;
    const f32 b = h01 + (h11 - h01) * fu;
    const f32 h = a + (b - a) * fw;
    return c.origin[1] + c.range_min + h * c.range_span;
}

// The height with the point moved onto the map (for the taps of the normal near an edge).
f32 TerrainCollision::HeightClamped(f32 x, f32 z) const
{
    const GpuTerrainCollider& c = collider_;
    const f32 max_x = c.origin[0] + static_cast<f32>(c.samples_x - 1) * c.cell;
    const f32 max_z = c.origin[2] + static_cast<f32>(c.samples_z - 1) * c.cell;
    const f32 cx = x < c.origin[0] ? c.origin[0] : (x > max_x ? max_x : x);
    const f32 cz = z < c.origin[2] ? c.origin[2] : (z > max_z ? max_z : z);
    bool inside = false;
    return HeightAt(cx, cz, &inside);
}

void TerrainCollision::Raycast(const particles::CollisionSegment& segment, particles::CollisionHit* hit) const
{
    ENGINE_ASSERT(hit != nullptr, "TerrainCollision::Raycast: null output");
    *hit = particles::CollisionHit();
    const Vec3& a = segment.from;
    const Vec3& b = segment.to;
    if (texels_ == nullptr || !IsFinite(a.x) || !IsFinite(a.y) || !IsFinite(a.z) || !IsFinite(b.x) || !IsFinite(b.y) ||
        !IsFinite(b.z))
    {
        return;
    }
    bool in_a = false;
    bool in_b = false;
    const f32 ha = HeightAt(a.x, a.z, &in_a);
    const f32 hb = HeightAt(b.x, b.z, &in_b);
    if (!in_a || !in_b)
    {
        return;
    }
    const f32 d0 = a.y - ha;
    const f32 d1 = b.y - hb;
    if (d0 < 0.0f)
    {
        hit->hit = true;
        hit->inside = true;
        hit->fraction = 0.0f;
        hit->point = a;
        hit->normal = Vec3(0.0f, 1.0f, 0.0f);
        return;
    }
    if (!(d1 < 0.0f))
    {
        return;
    }
    const f32 t = d0 / (d0 - d1);
    const f32 px = a.x + (b.x - a.x) * t;
    const f32 py = a.y + (b.y - a.y) * t;
    const f32 pz = a.z + (b.z - a.z) * t;
    const f32 cell = collider_.cell;
    const f32 nx = HeightClamped(px - cell, pz) - HeightClamped(px + cell, pz);
    const f32 nz = HeightClamped(px, pz - cell) - HeightClamped(px, pz + cell);
    const f32 ny = 2.0f * cell;
    const f32 len = Sqrt(nx * nx + ny * ny + nz * nz);
    hit->hit = true;
    hit->fraction = t;
    hit->point = Vec3(px, py, pz);
    hit->normal = Vec3(nx / len, ny / len, nz / len);
}

}  // namespace vse::particles_render
