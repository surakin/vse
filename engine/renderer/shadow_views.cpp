#include "renderer/shadow_views.h"

#include "lang/scalar.h"
#include "log/assert.h"

namespace vse::renderer
{

namespace
{

// Nearer than this to a lamp nothing casts: its own casing, mostly. A small light gets a hundredth of its radius.
constexpr f32 kLightNear = 0.05f;
// The near side is at least this part of the radius: with less, depth has no precision left at the far side and the far
// plane of the frustum cannot be told from the light's own plane.
constexpr f32 kLightNearOfRadius = 1e-4f;
// Smaller lights and narrower cones than these get the view of these.
constexpr f32 kMinLightRadius = 1e-3f;
constexpr f32 kMinSpotAngle = 1e-3f;
// The sun's cascades need a range of at least this part of the near distance, or their ends round to the same number.
constexpr f32 kMinCascadeRange = 1e-3f;
// A direction shorter than this gives no light (as FrameResources::WriteLights has it).
constexpr f32 kMinDirection = 1e-6f;
// How far back the sun's near side goes for casters on a device that cannot clamp depth.
constexpr f64 kMaxCasterReach = 10000.0;

struct Basis
{
    Vec3d right;
    Vec3d up;
    Vec3d forward;
};

// The axes of a view of what a light at `to_light` shines on: the shortest turn that takes straight down to its axis,
// applied to X and Z. It changes smoothly with the direction everywhere but at straight up, so a moving sun does not
// turn its map suddenly.
Basis ViewBasis(const Vec3& to_light)
{
    const Vec3d given = Vec3d(to_light) * -1.0;
    ENGINE_ASSERT(given.LengthSquared() > 0.0, "shadow view: the light has no direction");
    Basis b;
    b.forward = given.Normalized();
    const Vec3d f = b.forward;
    const f64 k = 1.0 - f.y;  // 1 + cos of the turn
    // The turn's image of the X axis; straight up has no shortest turn, and any right angle does.
    Vec3d right = k > 1e-9 ? Vec3d(1.0 - f.x * f.x / k, f.x, -f.x * f.z / k) : Vec3d(1, 0, 0);
    right = right - f * right.Dot(f);
    b.right = right.Normalized();
    b.up = b.right.Cross(f);
    return b;
}

// How much wider than its content a tile is.
f64 BorderScale(u32 tile_size, u32 border)
{
    ENGINE_ASSERT(border < tile_size && tile_size - border > border, "shadow view: the border fills the tile");
    return static_cast<f64>(tile_size) / static_cast<f64>(tile_size - 2 * border);
}

// The picture of a light at a point: a square pyramid along `b.forward` whose sides are at `tangent` from the axis.
ShadowView PerspectiveView(const Vec3& position, const Basis& b, f64 tangent, f32 light_radius, u32 tile_size)
{
    ENGINE_ASSERT(IsFinite(light_radius) && light_radius > 0.0f, "shadow view: the light needs a radius");
    const f32 radius = FMax(light_radius, kMinLightRadius);
    const f32 near_plane = FMax(FMin(kLightNear, radius * 0.01f), radius * kLightNearOfRadius);
    const Vec3 r = b.right.Narrow();
    const Vec3 u = b.up.Narrow();
    const Vec3 back = (b.forward * -1.0).Narrow();
    const Mat4 view = Mat4::FromColumns(Vec4(r.x, u.x, back.x, 0), Vec4(r.y, u.y, back.y, 0), Vec4(r.z, u.z, back.z, 0),
                                        Vec4(-r.Dot(position), -u.Dot(position), -back.Dot(position), 1));
    const f32 f = static_cast<f32>(1.0 / tangent);
    const f32 range = near_plane - radius;
    const Mat4 projection = Mat4::FromColumns(Vec4(f, 0, 0, 0), Vec4(0, -f, 0, 0), Vec4(0, 0, radius / range, -1),
                                              Vec4(0, 0, near_plane * (radius / range), 0));
    ShadowView out;
    out.view_projection = projection * view;
    out.frustum = ShadowFrustum(out.view_projection, false);
    out.texel_size = static_cast<f32>(2.0 * tangent / static_cast<f64>(tile_size));
    out.near_distance = near_plane;
    out.far_distance = radius;
    out.perspective = true;
    return out;
}

}  // namespace

u32 ShadowBorder(const ShadowPreset& preset)
{
    return preset.filter_width / 2 + 1 + static_cast<u32>(Ceil(FMax(preset.normal_offset, 0.0f)));
}

Frustum ShadowFrustum(const Mat4& view_projection, bool open_near)
{
    Frustum f = Frustum::FromViewProjection(view_projection);
    if (open_near)
    {
        f.planes[4] = f.planes[5];
    }
    return f;
}

Array<f32, kMaxShadowCascades + 1> CascadeSplits(f32 near_plane, f32 distance, u32 count)
{
    ENGINE_ASSERT(near_plane > 0.0f && distance > near_plane, "cascade splits: need 0 < near < distance");
    ENGINE_ASSERT(count >= 1 && count <= kMaxShadowCascades, "cascade splits: the count is out of range");
    Array<f32, kMaxShadowCascades + 1> out;
    for (f32& split : out)
    {
        split = distance;
    }
    out[0] = near_plane;
    for (u32 i = 1; i < count; ++i)
    {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(count);
        const f32 logarithmic = near_plane * Pow(distance / near_plane, t);
        const f32 even = near_plane + (distance - near_plane) * t;
        out[i] = even + (logarithmic - even) * kCascadeLogarithmic;
    }
    return out;
}

BoundingSphere CascadeSphere(const Camera& camera, f32 near_distance, f32 far_distance)
{
    ENGINE_ASSERT(near_distance >= 0.0f && far_distance > near_distance, "cascade sphere: need 0 <= near < far");
    const f64 n = near_distance;
    const f64 f = far_distance;
    const f64 ty = Tan(static_cast<f64>(camera.fov_y) * 0.5);
    const f64 tx = ty * static_cast<f64>(camera.aspect);
    const f64 k2 = tx * tx + ty * ty;  // the corners lie at sqrt(k2) from the axis for each metre along it
    // The center at the same distance from the near and the far corners, or at the far end when it would be past it.
    const f64 center = FMin(0.5 * (f + n) * (1.0 + k2), f);
    const f64 to_far = f - center;
    BoundingSphere s;
    s.center = camera.position + camera.Forward() * static_cast<f32>(center);
    s.radius = static_cast<f32>(Sqrt(to_far * to_far + f * f * k2));
    return s;
}

ShadowView SunShadowView(const SunViewDesc& desc)
{
    ENGINE_ASSERT(IsFinite(desc.sphere.radius) && desc.sphere.radius > 0.0f, "sun view: the sphere needs a radius");
    const f64 half = static_cast<f64>(desc.sphere.radius) * BorderScale(desc.tile_size, desc.border);
    const f64 texel = 2.0 * half / static_cast<f64>(desc.tile_size);
    const Basis b = ViewBasis(desc.to_light);
    const Vec3d center = desc.render_origin + Vec3d(desc.sphere.center);
    // Whole texels from the world's zero, in double precision, and only then relative to the render origin.
    const auto snapped = [&](const Vec3d& axis)
    { return Floor(center.Dot(axis) / texel + 0.5) * texel - desc.render_origin.Dot(axis); };
    const f64 x = snapped(b.right);
    const f64 y = snapped(b.up);
    const f64 z = snapped(b.forward);
    // Along the light: the sphere, the half texel it moved and what the filter's points add.
    const f64 reach = static_cast<f64>(desc.sphere.radius) + texel * static_cast<f64>(desc.border + 1);
    f64 first = -reach;
    if (desc.casters != nullptr && !desc.casters->IsEmpty())
    {
        const Vec3d lo(desc.casters->min);
        const Vec3d hi(desc.casters->max);
        const Vec3d& f = b.forward;
        // The corner of the box nearest the light. An axis the light does not travel along adds nothing, unbounded
        // or not.
        const auto nearest = [](f64 direction, f64 low, f64 high)
        { return direction == 0.0 ? 0.0 : direction * (direction > 0.0 ? low : high); };
        const f64 depth = nearest(f.x, lo.x, hi.x) + nearest(f.y, lo.y, hi.y) + nearest(f.z, lo.z, hi.z) - z;
        first = FMax(FMin(first, depth - texel), -reach - kMaxCasterReach);
    }
    const f64 range = reach - first;
    const Vec3d r = b.right * (1.0 / half);
    const Vec3d u = b.up * (-1.0 / half);  // clip space has Y down
    const Vec3d d = b.forward * (1.0 / range);
    const auto column = [](f64 cx, f64 cy, f64 cz, f32 w)
    { return Vec4(static_cast<f32>(cx), static_cast<f32>(cy), static_cast<f32>(cz), w); };
    ShadowView out;
    out.view_projection = Mat4::FromColumns(column(r.x, u.x, d.x, 0), column(r.y, u.y, d.y, 0),
                                            column(r.z, u.z, d.z, 0),
                                            column(-x / half, y / half, -(z + first) / range, 1));
    out.open_near = true;
    out.frustum = ShadowFrustum(out.view_projection, true);
    out.texel_size = static_cast<f32>(texel);
    out.near_distance = static_cast<f32>(first);
    out.far_distance = static_cast<f32>(reach);
    return out;
}

u32 SunCascades(const Camera& camera, const Vec3& to_light, const Vec3d& render_origin, const ShadowPreset& preset,
                f32 distance, const Aabb* casters, Array<ShadowCascade, kMaxShadowCascades>* out)
{
    const f32 end = FMin(distance, camera.far_plane);
    if (preset.cascade_count == 0 || !(end - camera.near_plane > camera.near_plane * kMinCascadeRange) ||
        !(to_light.Length() > kMinDirection))
    {
        return 0;
    }
    const Array<f32, kMaxShadowCascades + 1> splits = CascadeSplits(camera.near_plane, end, preset.cascade_count);
    SunViewDesc desc;
    desc.to_light = to_light;
    desc.render_origin = render_origin;
    desc.tile_size = preset.cascade_size;
    desc.border = ShadowBorder(preset);
    desc.casters = casters;
    for (u32 i = 0; i < preset.cascade_count; ++i)
    {
        ShadowCascade& c = (*out)[i];
        c.near_distance = i == 0 ? splits[0] : (*out)[i - 1].blend_distance;
        c.far_distance = splits[i + 1];
        c.blend_distance = c.far_distance - (c.far_distance - splits[i]) * kCascadeBlend;
        c.sphere = CascadeSphere(camera, c.near_distance, c.far_distance);
        desc.sphere = c.sphere;
        c.view = SunShadowView(desc);
    }
    return preset.cascade_count;
}

ShadowView SpotShadowView(const Light& light, u32 tile_size, u32 border)
{
    ENGINE_ASSERT(light.outer_cone > 0.0f, "spot shadow view: the light has no cone");
    const f32 angle = FMax(FMin(light.outer_cone, kMaxSpotShadowAngle), kMinSpotAngle);
    const f64 tangent = Tan(static_cast<f64>(angle));
    // Without a direction the light shines straight down, as FrameResources::WriteLights has it.
    const Vec3 to_light = light.direction.Length() > kMinDirection ? light.direction : Vec3(0, 1, 0);
    return PerspectiveView(light.position, ViewBasis(to_light), tangent * BorderScale(tile_size, border), light.radius,
                           tile_size);
}

namespace
{

Basis FaceBasis(u32 face)
{
    ENGINE_ASSERT(face < kPointShadowFaces, "point shadow view: there are six faces");
    const f64 sign = (face & 1) == 0 ? 1.0 : -1.0;
    Basis b;
    b.forward = Vec3d(face / 2 == 0 ? sign : 0.0, face / 2 == 1 ? sign : 0.0, face / 2 == 2 ? sign : 0.0);
    b.up = face / 2 == 1 ? Vec3d(0, 0, 1) : Vec3d(0, 1, 0);
    b.right = b.forward.Cross(b.up);
    return b;
}

}  // namespace

bool PointFaceSeen(const Frustum& camera, const Light& light, u32 face)
{
    const Basis b = FaceBasis(face);
    const Vec3 forward = b.forward.Narrow() * light.radius;
    const Vec3 right = b.right.Narrow() * light.radius;
    const Vec3 up = b.up.Narrow() * light.radius;
    Array<Vec3, 5> corners = {light.position, light.position + forward + right + up,
                              light.position + forward + right - up, light.position + forward - right + up,
                              light.position + forward - right - up};
    for (const Plane& plane : camera.planes)
    {
        bool outside = true;
        for (const Vec3& corner : corners)
        {
            outside = outside && plane.Distance(corner) < 0.0f;
        }
        if (outside)
        {
            return false;
        }
    }
    return true;
}

ShadowView PointShadowView(const Light& light, u32 face, u32 tile_size, u32 border)
{
    const Basis b = FaceBasis(face);
    return PerspectiveView(light.position, b, BorderScale(tile_size, border), light.radius, tile_size);
}

ShadowViewData MakeShadowViewData(const ShadowView& view, const rhi::ScissorRect& tile, u32 map_width, u32 map_height,
                                  const ShadowPreset& preset)
{
    ENGINE_ASSERT(map_width > 0 && map_height > 0 && tile.width > 0 && tile.height > 0,
                  "shadow view data: the texture or the tile is empty");
    const f32 texel_x = 1.0f / static_cast<f32>(map_width);
    const f32 texel_y = 1.0f / static_cast<f32>(map_height);
    const f32 x = static_cast<f32>(tile.x) * texel_x;
    const f32 y = static_cast<f32>(tile.y) * texel_y;
    const f32 width = static_cast<f32>(tile.width) * texel_x;
    const f32 height = static_cast<f32>(tile.height) * texel_y;
    ShadowViewData out;
    // Clip space's -1 to 1 onto the tile.
    out.to_map = Mat4::FromColumns(Vec4(0.5f * width, 0, 0, 0), Vec4(0, 0.5f * height, 0, 0), Vec4(0, 0, 1, 0),
                                   Vec4(x + 0.5f * width, y + 0.5f * height, 0, 1)) *
                 view.view_projection;
    out.bounds = Vec4(x + 0.5f * texel_x, y + 0.5f * texel_y, x + width - 0.5f * texel_x, y + height - 0.5f * texel_y);
    // z: a fixed offset (the sun's texels are one size); w: an offset for each metre of distance from a light
    const f32 offset = view.texel_size * preset.normal_offset;
    out.range = view.perspective ? Vec4(0, 0, 0, offset) : Vec4(0, 0, offset, 0);
    out.texel = Vec4(texel_x, texel_y, static_cast<f32>(preset.filter_width), 0);
    return out;
}

rhi::ScissorRect SunTile(const ShadowPreset& preset, u32 cascade)
{
    const u32 size = preset.cascade_size;
    return rhi::ScissorRect{static_cast<i32>(cascade % 2 * size), static_cast<i32>(cascade / 2 * size), size, size};
}

u32 ShadowFaceOf(const Vec3& direction)
{
    const f32 x = Abs(direction.x);
    const f32 y = Abs(direction.y);
    const f32 z = Abs(direction.z);
    if (x >= y && x >= z)
    {
        return direction.x >= 0.0f ? 0 : 1;
    }
    if (y >= z)
    {
        return direction.y >= 0.0f ? 2 : 3;
    }
    return direction.z >= 0.0f ? 4 : 5;
}

}  // namespace vse::renderer
