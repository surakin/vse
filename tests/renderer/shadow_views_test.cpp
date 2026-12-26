// The views of the shadow maps: cascades that hold their part of the view and stay on the world's texel grid, a spot
// light's cone and a point light's six faces (Phase 35 Day 648).
#include "containers/array.h"

#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "renderer/render_scene.h"
#include "renderer/shadow_views.h"

using namespace vse;
using namespace vse::renderer;

namespace
{

constexpr f32 kHalfPi = 1.5707964f;

// A repeatable pseudo-random number in [low, high).
struct Random
{
    u32 state = 12345;
    f32 Next(f32 low, f32 high)
    {
        state = state * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<f32>(state >> 8) / 16777216.0f;
    }
    Vec3 Direction()
    {
        for (;;)
        {
            const Vec3 v(Next(-1, 1), Next(-1, 1), Next(-1, 1));
            if (v.LengthSquared() > 0.01f && v.LengthSquared() < 1.0f)
            {
                return v.Normalized();
            }
        }
    }
};

Vec4 Clip(const Mat4& m, const Vec3& p)
{
    return m * Vec4(p.x, p.y, p.z, 1.0f);
}

// Where a scene point lands in a tile, in texels.
Vec2d Texel(const Mat4& m, const Vec3& p, u32 tile_size)
{
    const Vec4 c = Clip(m, p);
    return Vec2d((static_cast<f64>(c.x) / static_cast<f64>(c.w) * 0.5 + 0.5) * tile_size,
                 (static_cast<f64>(c.y) / static_cast<f64>(c.w) * 0.5 + 0.5) * tile_size);
}

// How far `a` is from the nearest whole number.
f64 FromWhole(f64 a)
{
    return Abs(a - Floor(a + 0.5));
}

// The corner of a camera's view at a distance along its axis.
Vec3 Corner(const Camera& camera, f32 distance, f32 sx, f32 sy)
{
    const f32 ty = Tan(camera.fov_y * 0.5f) * distance;
    return camera.position + camera.Forward() * distance + camera.Right() * (sx * ty * camera.aspect) +
           camera.Up() * (sy * ty);
}

Camera CameraAt(const Vec3& eye, const Vec3& forward)
{
    const Vec3 up = Abs(forward.y) > 0.99f ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
    return MakeLookAtCamera(eye, eye + forward, up);
}

Aabb BoxAt(const Vec3& center, f32 half)
{
    return Aabb::FromMinMax(center - Vec3(half, half, half), center + Vec3(half, half, half));
}

bool Sees(const Frustum& frustum, const Vec3& center, f32 half)
{
    Bounds b;
    b.box = BoxAt(center, half);
    b.sphere.center = center;
    b.sphere.radius = half * 1.7320508f;
    return frustum.Visible(b);
}

// Directions toward a light: straight up, straight down, the other axes, almost up and some slanted ones.
const Vec3 kDirections[] = {Vec3(0, -1, 0),    Vec3(0, 1, 0),      Vec3(1, 0, 0),         Vec3(-1, 0, 0),
                            Vec3(0, 0, 1),     Vec3(0, 0, -1),     Vec3(1e-4f, 1, 0),     Vec3(0, 1, -1e-6f),
                            Vec3(0.3f, -2, 1), Vec3(-5, -0.1f, 2), Vec3(0.2f, 0.9f, 0.1f)};

}  // namespace

TEST_CASE("Cascade splits rise from the near plane to the shadow distance", "[renderer][shadows]")
{
    for (u32 count = 1; count <= kMaxShadowCascades; ++count)
    {
        const Array<f32, kMaxShadowCascades + 1> s = CascadeSplits(0.1f, 80.0f, count);
        CHECK(s[0] == 0.1f);
        CHECK(s[count] == 80.0f);
        for (u32 i = 0; i < count; ++i)
        {
            CHECK(s[i] < s[i + 1]);
        }
        for (u32 i = count; i <= kMaxShadowCascades; ++i)
        {
            CHECK(s[i] == 80.0f);
        }
    }
    // Between the even and the logarithmic step, nearer to the logarithmic one.
    const Array<f32, kMaxShadowCascades + 1> two = CascadeSplits(1.0f, 100.0f, 2);
    CHECK(two[1] > 10.0f);
    CHECK(two[1] < 0.5f * (10.0f + 50.5f));
}

TEST_CASE("Each cascade holds its part of the view, for any light", "[renderer][shadows]")
{
    Random random;
    for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
    {
        const ShadowPreset preset = ShadowPresetOf(quality);
        const f64 border = ShadowBorder(preset);
        for (const Vec3& light : kDirections)
        {
            for (u32 round = 0; round < 8; ++round)
            {
                Camera camera = CameraAt(Vec3(random.Next(-50, 50), random.Next(-5, 20), random.Next(-50, 50)),
                                         random.Direction());
                camera.fov_y = random.Next(0.3f, 2.2f);
                camera.aspect = random.Next(0.5f, 2.5f);
                Array<ShadowCascade, kMaxShadowCascades> c;
                const u32 count = SunCascades(camera, light, Vec3d(0, 0, 0), preset, 80.0f, nullptr, &c);
                REQUIRE(count == preset.cascade_count);
                CHECK(c[0].near_distance == camera.near_plane);
                CHECK(c[count - 1].far_distance == 80.0f);
                f64 outside = 0.0;
                for (u32 i = 0; i < count; ++i)
                {
                    if (i > 0)
                    {  // the next cascade covers the part where the two are mixed
                        CHECK(c[i].near_distance == c[i - 1].blend_distance);
                        CHECK(c[i].near_distance < c[i - 1].far_distance);
                    }
                    CHECK(c[i].view.open_near);
                    for (u32 corner = 0; corner < 8; ++corner)
                    {
                        const Vec3 p = Corner(camera, (corner & 4) != 0 ? c[i].far_distance : c[i].near_distance,
                                              (corner & 1) != 0 ? 1.0f : -1.0f, (corner & 2) != 0 ? 1.0f : -1.0f);
                        const Vec2d t = Texel(c[i].view.view_projection, p, preset.cascade_size);
                        // Half a texel for the move to the grid, a little for rounding.
                        const f64 low = border - 0.55;
                        const f64 high = preset.cascade_size - low;
                        outside = FMax(outside, FMax(FMax(low - t.x, t.x - high), FMax(low - t.y, t.y - high)));
                        const f64 z = static_cast<f64>(Clip(c[i].view.view_projection, p).z);
                        CHECK(z > 0.0);
                        CHECK(z < 1.0);
                    }
                }
                CHECK(outside <= 0.0);
            }
        }
    }
}

TEST_CASE("A cascade's sphere is no larger than its part of the view needs", "[renderer][shadows]")
{
    for (const f32 fov : {0.3f, 1.0f, 2.2f})
    {
        for (const f32 from : {0.1f, 5.0f, 60.0f})
        {
            Camera camera = CameraAt(Vec3(4, 5, 6), Vec3(1, -1, 2));
            camera.fov_y = fov;
            const BoundingSphere s = CascadeSphere(camera, from, 80.0f);
            const f32 to_far = (Corner(camera, 80.0f, 1, 1) - s.center).Length();
            const f32 to_near = (Corner(camera, from, -1, 1) - s.center).Length();
            CHECK(Abs(to_far - s.radius) < 1e-2f);
            CHECK(to_near < s.radius + 1e-2f);
            // It touches the near corners too, or it is the circle around the far ones and cannot be smaller.
            const f32 along = (s.center - camera.position).Dot(camera.Forward());
            CHECK((Abs(to_near - s.radius) < 1e-2f || Abs(along - 80.0f) < 1e-2f));
        }
    }
}

TEST_CASE("The sun's view is a turn of the world without a mirror, and depth grows along the light",
          "[renderer][shadows]")
{
    for (const Vec3& light : kDirections)
    {
        SunViewDesc desc;
        desc.to_light = light;
        desc.sphere.radius = 10.0f;
        desc.tile_size = 1024;
        desc.border = 4;
        const ShadowView v = SunShadowView(desc);
        const Mat4& m = v.view_projection;
        const Vec3 x(m.col[0].x, m.col[1].x, m.col[2].x);
        const Vec3 y(m.col[0].y, m.col[1].y, m.col[2].y);
        const Vec3 z(m.col[0].z, m.col[1].z, m.col[2].z);
        const Vec3 along = light.Normalized() * -1.0f;
        CHECK((z.Normalized() - along).Length() < 1e-5f);
        CHECK(Abs(x.Normalized().Dot(y.Normalized())) < 1e-5f);
        CHECK(Abs(x.Normalized().Dot(along)) < 1e-5f);
        CHECK(Abs(x.Length() - y.Length()) < 1e-6f);
        // The camera's own projection: right, down and forward are right-handed in that order.
        CHECK(x.Normalized().Cross(y.Normalized()).Dot(along) > 0.999f);
        CHECK(Abs(v.texel_size * 1024.0f * x.Length() - 2.0f) < 1e-4f);
        // Depth 0 and 1 are at the distances it says, from the middle of the picture.
        const f64 middle = static_cast<f64>(Clip(m, Vec3(0, 0, 0)).z);
        const f64 expected = static_cast<f64>(-v.near_distance) / static_cast<f64>(v.far_distance - v.near_distance);
        CHECK(Abs(middle - expected) < 1e-3);
    }
    const Camera camera = CameraAt(Vec3(0, 0, 0), Vec3(0, 0, -1));
    const Mat4 c = camera.ViewProjection();
    const Vec3 cx(c.col[0].x, c.col[1].x, c.col[2].x);
    const Vec3 cy(c.col[0].y, c.col[1].y, c.col[2].y);
    CHECK(cx.Cross(cy).Dot(camera.Forward()) > 0.0f);  // as the camera's
}

TEST_CASE("The sun's axes turn smoothly as it crosses the sky", "[renderer][shadows]")
{
    SunViewDesc desc;
    desc.sphere.radius = 1.0f;
    desc.tile_size = 256;
    Vec3 last;
    for (u32 i = 0; i <= 1000; ++i)
    {
        const f32 a = static_cast<f32>(i) * 0.001f * 2.0f * kHalfPi;
        desc.to_light = Vec3(Cos(a), Sin(a), 0.2f);
        const Mat4 m = SunShadowView(desc).view_projection;
        const Vec3 x = Vec3(m.col[0].x, m.col[1].x, m.col[2].x).Normalized();
        if (i > 0)
        {
            REQUIRE((x - last).Length() < 0.02f);
        }
        last = x;
    }
}

TEST_CASE("Turning or moving the camera never changes a cascade's size", "[renderer][shadows]")
{
    Random random;
    const ShadowPreset preset = ShadowPresetOf(ShadowQuality::High);
    Array<ShadowCascade, kMaxShadowCascades> first;
    const Vec3 light(0.4f, 1.0f, 0.2f);
    REQUIRE(SunCascades(CameraAt(Vec3(0, 0, 0), Vec3(0, 0, -1)), light, Vec3d(0, 0, 0), preset, 80.0f, nullptr,
                        &first) == 4);
    for (u32 round = 0; round < 200; ++round)
    {
        const Camera camera = CameraAt(Vec3(random.Next(-900, 900), random.Next(-90, 90), random.Next(-900, 900)),
                                       random.Direction());
        Array<ShadowCascade, kMaxShadowCascades> c;
        REQUIRE(SunCascades(camera, light, Vec3d(random.Next(-1e5f, 1e5f), 0, 7), preset, 80.0f, nullptr, &c) == 4);
        for (u32 i = 0; i < 4; ++i)
        {
            REQUIRE(c[i].sphere.radius == first[i].sphere.radius);
            REQUIRE(c[i].view.texel_size == first[i].view.texel_size);
        }
    }
}

TEST_CASE("The texel grid stays in the world while the camera and the origin move", "[renderer][shadows]")
{
    Random random;
    const ShadowPreset preset = ShadowPresetOf(ShadowQuality::Medium);
    const Vec3 lights[] = {Vec3(0.4f, 1.0f, 0.2f), Vec3(0, -1, 0), Vec3(0, 1, 0), Vec3(1, 0.05f, 0)};
    // Near the world's zero and 100 km out.
    const Vec3d places[] = {Vec3d(0, 0, 0), Vec3d(100000.0, 250.0, -100000.0)};
    for (const Vec3& light : lights)
    {
        for (const Vec3d& place : places)
        {
            bool have = false;
            Vec2d first[kMaxShadowCascades];
            f64 first_depth[kMaxShadowCascades] = {};
            f64 worst = 0.0;
            f64 worst_depth = 0.0;
            for (u32 round = 0; round < 200; ++round)
            {
                // The world point `place` seen from an origin and a camera of any fraction. The origin keeps to steps
                // that single precision holds, as the scene's own positions do.
                const Vec3d origin = place + Vec3d(static_cast<f64>(Floor(random.Next(-800, 800))) * 0.125,
                                                   static_cast<f64>(Floor(random.Next(-80, 80))) * 0.125,
                                                   static_cast<f64>(Floor(random.Next(-800, 800))) * 0.125);
                const Vec3 point = (place - origin).Narrow();
                const Camera camera = CameraAt(point + Vec3(random.Next(-3, 3), random.Next(-3, 3), random.Next(-3, 3)),
                                               random.Direction());
                Array<ShadowCascade, kMaxShadowCascades> c;
                const u32 count = SunCascades(camera, light, origin, preset, 80.0f, nullptr, &c);
                REQUIRE(count == 3);
                for (u32 i = 0; i < count; ++i)
                {
                    const ShadowView& v = c[i].view;
                    const Vec2d t = Texel(v.view_projection, point, preset.cascade_size);
                    const f64 depth = static_cast<f64>(Clip(v.view_projection, point).z) *
                                      static_cast<f64>(v.far_distance - v.near_distance) /
                                      static_cast<f64>(v.texel_size);
                    if (!have)
                    {
                        first[i] = t;
                        first_depth[i] = depth;
                    }
                    worst = FMax(worst, FMax(FromWhole(t.x - first[i].x), FromWhole(t.y - first[i].y)));
                    worst_depth = FMax(worst_depth, FromWhole(depth - first_depth[i]));
                }
                have = true;
            }
            CHECK(worst < 0.01);
            CHECK(worst_depth < 0.01);
        }
    }
}

TEST_CASE("A caster above the cascade is found, and drawn without depth clamp", "[renderer][shadows]")
{
    SunViewDesc desc;
    desc.to_light = Vec3(0, 1, 0);
    desc.sphere.radius = 10.0f;
    desc.tile_size = 512;
    desc.border = 3;
    const ShadowView clamped = SunShadowView(desc);
    CHECK(Sees(clamped.frustum, Vec3(0, 500, 0), 1.0f));
    CHECK(Clip(clamped.view_projection, Vec3(0, 500, 0)).z < 0.0f);  // flattened by the pipeline's clamp
    CHECK_FALSE(Sees(clamped.frustum, Vec3(0, -500, 0), 1.0f));
    CHECK_FALSE(Sees(clamped.frustum, Vec3(40, 500, 0), 1.0f));
    CHECK_FALSE(Sees(clamped.frustum, Vec3(0, 500, -40), 1.0f));

    const Aabb casters = Aabb::FromMinMax(Vec3(-300, -20, -300), Vec3(300, 501, 300));
    desc.casters = &casters;
    const ShadowView back = SunShadowView(desc);
    CHECK(Clip(back.view_projection, Vec3(0, 501, 0)).z >= 0.0f);
    CHECK(Clip(back.view_projection, Vec3(0, -10, 0)).z < 1.0f);
    CHECK(back.texel_size == clamped.texel_size);
    CHECK(back.far_distance == clamped.far_distance);
    CHECK(Sees(back.frustum, Vec3(0, 500, 0), 1.0f));

    // A box that ends below the picture's near side, an empty one and an unbounded one.
    const Aabb low = BoxAt(Vec3(0, 0, 0), 1.0f);
    desc.casters = &low;
    CHECK(SunShadowView(desc).near_distance == clamped.near_distance);
    const Aabb none = Aabb::Empty();
    desc.casters = &none;
    CHECK(SunShadowView(desc).near_distance == clamped.near_distance);
    const f32 inf = Limits<f32>::Infinity();
    const Aabb all = Aabb::FromMinMax(Vec3(-inf, -inf, -inf), Vec3(inf, inf, inf));
    desc.casters = &all;
    const ShadowView far_back = SunShadowView(desc);
    CHECK(far_back.near_distance < -9999.0f);
    CHECK(far_back.near_distance > -10100.0f);
    CHECK(IsFinite(Clip(far_back.view_projection, Vec3(0, 0, 0)).z));
}

TEST_CASE("Shadows that end before the camera's view begins have no cascades", "[renderer][shadows]")
{
    Camera camera = CameraAt(Vec3(0, 0, 0), Vec3(0, 0, -1));
    camera.near_plane = 20.0f;
    Array<ShadowCascade, kMaxShadowCascades> c;
    const ShadowPreset preset = ShadowPresetOf(ShadowQuality::Medium);
    CHECK(SunCascades(camera, Vec3(0, 1, 0), Vec3d(0, 0, 0), preset, 10.0f, nullptr, &c) == 0);
    CHECK(SunCascades(camera, Vec3(0, 1, 0), Vec3d(0, 0, 0), preset, 20.0f, nullptr, &c) == 0);
    CHECK(SunCascades(camera, Vec3(0, 1, 0), Vec3d(0, 0, 0), ShadowPresetOf(ShadowQuality::Off), 80.0f, nullptr, &c) ==
          0);
    camera.far_plane = 30.0f;
    REQUIRE(SunCascades(camera, Vec3(0, 1, 0), Vec3d(0, 0, 0), preset, 80.0f, nullptr, &c) == 3);
    CHECK(c[2].far_distance == 30.0f);
}

TEST_CASE("A spot light's view holds its cone inside the border", "[renderer][shadows]")
{
    Random random;
    Light light;
    light.type = LightType::Spot;
    light.radius = 12.0f;
    light.position = Vec3(3, 4, -5);
    constexpr u32 kTile = 256;
    constexpr u32 kBorder = 4;
    for (const Vec3& direction : kDirections)
    {
        light.direction = direction;
        const Vec3 axis = direction.Normalized() * -1.0f;  // a spot light shines along -direction
        for (const f32 cone : {0.05f, 0.7f, 1.3f, kMaxSpotShadowAngle, kHalfPi})
        {
            light.outer_cone = cone;
            const ShadowView v = SpotShadowView(light, kTile, kBorder);
            CHECK_FALSE(v.open_near);
            CHECK(v.far_distance == 12.0f);
            const f32 held = FMin(cone, kMaxSpotShadowAngle);
            for (u32 i = 0; i < 64; ++i)
            {
                const Vec3 side = random.Direction().Cross(axis);
                if (side.LengthSquared() < 0.01f)
                {
                    continue;
                }
                // A point on the cone's edge.
                const Vec3 p = light.position +
                               (axis * Cos(held) + side.Normalized() * Sin(held)) * random.Next(2.0f, 11.0f);
                const Vec2d t = Texel(v.view_projection, p, kTile);
                REQUIRE(t.x > kBorder - 0.1);
                REQUIRE(t.y > kBorder - 0.1);
                REQUIRE(t.x < kTile - kBorder + 0.1);
                REQUIRE(t.y < kTile - kBorder + 0.1);
                const Vec4 clip = Clip(v.view_projection, p);
                REQUIRE(clip.z > 0.0f);
                REQUIRE(clip.z < clip.w);
                REQUIRE(Sees(v.frustum, p, 0.01f));
            }
            // Behind the lamp and past its radius nothing casts.
            CHECK_FALSE(Sees(v.frustum, light.position - axis * 2.0f, 0.1f));
            CHECK_FALSE(Sees(v.frustum, light.position + axis * 14.0f, 0.1f));
        }
    }
}

TEST_CASE("Every direction from a point light falls inside the face chosen for it", "[renderer][shadows]")
{
    Random random;
    Light light;
    light.type = LightType::Point;
    light.radius = 9.0f;
    light.position = Vec3(-2, 1, 30);
    for (const u32 tile : {128u, 512u})
    {
        for (const u32 border : {1u, 6u})
        {
            ShadowView faces[kPointShadowFaces];
            for (u32 f = 0; f < kPointShadowFaces; ++f)
            {
                faces[f] = PointShadowView(light, f, tile, border);
            }
            const auto check = [&](const Vec3& d)
            {
                const Vec3 p = light.position + d;
                const u32 face = ShadowFaceOf(d);
                const Vec2d t = Texel(faces[face].view_projection, p, tile);
                const f64 low = border - 0.05;
                REQUIRE(t.x >= low);
                REQUIRE(t.y >= low);
                REQUIRE(t.x <= tile - low);
                REQUIRE(t.y <= tile - low);
                const Vec4 clip = Clip(faces[face].view_projection, p);
                REQUIRE(clip.z > 0.0f);
                REQUIRE(clip.z < clip.w);
                REQUIRE(Sees(faces[face].frustum, p, 0.01f));
            };
            for (u32 i = 0; i < 2000; ++i)
            {
                check(random.Direction() * random.Next(0.5f, 5.0f));
            }
            // The axes, the edges and the corners, where two or three faces meet.
            for (i32 x = -1; x <= 1; ++x)
            {
                for (i32 y = -1; y <= 1; ++y)
                {
                    for (i32 z = -1; z <= 1; ++z)
                    {
                        if (x != 0 || y != 0 || z != 0)
                        {
                            check(Vec3(static_cast<f32>(x), static_cast<f32>(y), static_cast<f32>(z)));
                        }
                    }
                }
            }
        }
    }
    CHECK(ShadowFaceOf(Vec3(1, 0, 0)) == 0);
    CHECK(ShadowFaceOf(Vec3(-1, 0, 0)) == 1);
    CHECK(ShadowFaceOf(Vec3(0, 1, 0)) == 2);
    CHECK(ShadowFaceOf(Vec3(0, -1, 0)) == 3);
    CHECK(ShadowFaceOf(Vec3(0, 0, 1)) == 4);
    CHECK(ShadowFaceOf(Vec3(0, 0, -1)) == 5);
    CHECK(ShadowFaceOf(Vec3(0, 0, 0)) == 0);
    CHECK(ShadowFaceOf(Vec3(-1, 1, -1)) == 1);  // X before Y before Z
    CHECK(ShadowFaceOf(Vec3(0, -1, 1)) == 3);
}

TEST_CASE("Depth in a light's view follows the distances it reports", "[renderer][shadows]")
{
    Light light;
    light.type = LightType::Point;
    for (const f32 radius : {0.004f, 1.0f, 200.0f})
    {
        light.radius = radius;
        const ShadowView v = PointShadowView(light, 3, 256, 4);
        CHECK(v.near_distance > 0.0f);
        CHECK(v.near_distance <= 0.05f);
        CHECK(v.far_distance == radius);
        const Vec4 near_clip = Clip(v.view_projection, Vec3(0, -v.near_distance, 0));
        const Vec4 far_clip = Clip(v.view_projection, Vec3(0, -radius, 0));
        CHECK(Abs(near_clip.z / near_clip.w) < 1e-3f);
        CHECK(Abs(far_clip.z / far_clip.w - 1.0f) < 1e-3f);
        // One texel at a metre.
        const f64 texels = Texel(v.view_projection, Vec3(v.texel_size, -1, 0), 256).x -
                           Texel(v.view_projection, Vec3(0, -1, 0), 256).x;
        CHECK(Abs(Abs(texels) - 1.0) < 1e-2);
    }
}

TEST_CASE("A light's own direction gives the picture of what it lights", "[renderer][shadows]")
{
    // A lamp and a sun above a floor, as the render scene and the lighting shaders have them: direction points up,
    // toward the light.
    Light lamp;
    lamp.type = LightType::Spot;
    lamp.position = Vec3(0, 5, 0);
    lamp.direction = Vec3(0, 1, 0);
    lamp.radius = 10.0f;
    const ShadowView spot = SpotShadowView(lamp, 256, 4);
    CHECK(Sees(spot.frustum, Vec3(0, 1, 0), 0.5f));
    CHECK_FALSE(Sees(spot.frustum, Vec3(0, 9, 0), 0.5f));
    // Without a direction it is lit as if from above, so its shadow is too.
    lamp.direction = Vec3(0, 0, 0);
    CHECK(Sees(SpotShadowView(lamp, 256, 4).frustum, Vec3(0, 1, 0), 0.5f));

    Light sun;
    sun.direction = Vec3(0, 1, 0);
    const Camera camera = CameraAt(Vec3(0, 2, 0), Vec3(0, 0, -1));
    const ShadowPreset preset = ShadowPresetOf(ShadowQuality::Low);
    Array<ShadowCascade, kMaxShadowCascades> c;
    REQUIRE(SunCascades(camera, sun.direction, Vec3d(0, 0, 0), preset, 20.0f, nullptr, &c) == 2);
    CHECK(Sees(c[0].view.frustum, Vec3(0, 300, -1), 1.0f));
    CHECK_FALSE(Sees(c[0].view.frustum, Vec3(0, -300, -1), 1.0f));
    const f32 high = Clip(c[0].view.view_projection, Vec3(0, 2, -1)).z;
    CHECK(high < Clip(c[0].view.view_projection, Vec3(0, 1, -1)).z);  // nearer to the sun
    sun.direction = Vec3(0, 0, 0);
    CHECK(SunCascades(camera, sun.direction, Vec3d(0, 0, 0), preset, 20.0f, nullptr, &c) == 0);
}

TEST_CASE("Every light a scene accepts has a view", "[renderer][shadows]")
{
    for (const f32 radius : {1e-43f, 1e-6f, 0.01f, 500.0f, 1e5f, 1e8f, 1e30f})
    {
        for (const f32 cone : {1e-25f, 1e-4f, 0.7f, kHalfPi})
        {
            Light light;
            light.type = LightType::Spot;
            light.radius = radius;
            light.outer_cone = cone;
            const ShadowView spot = SpotShadowView(light, 256, 4);
            light.type = LightType::Point;
            const ShadowView point = PointShadowView(light, 3, 256, 4);
            for (const ShadowView& v : {spot, point})
            {
                REQUIRE(v.near_distance > 0.0f);
                REQUIRE(v.near_distance < v.far_distance);
                const f32 middle = v.near_distance + (v.far_distance - v.near_distance) * 0.5f;
                REQUIRE(v.frustum.planes[4].Distance(Vec3(0, -middle, 0)) > 0.0f);
                REQUIRE(v.frustum.planes[5].Distance(Vec3(0, -middle, 0)) > 0.0f);
                REQUIRE(v.frustum.planes[5].Distance(Vec3(0, -v.far_distance * 1.1f, 0)) < 0.0f);
            }
        }
    }
}

TEST_CASE("A shadow distance next to the camera's near plane is safe", "[renderer][shadows]")
{
    Camera camera = CameraAt(Vec3(0, 0, 0), Vec3(0, 0, -1));
    const ShadowPreset preset = ShadowPresetOf(ShadowQuality::High);
    Array<ShadowCascade, kMaxShadowCascades> c;
    for (const f32 near_plane : {0.001f, 0.1f, 10.0f, 900.0f})
    {
        camera.near_plane = near_plane;
        for (const f32 more : {1e-7f, 1e-6f, 1e-5f, 1e-4f, 9e-4f, 1.1e-3f, 2e-3f, 0.1f})
        {
            const u32 count = SunCascades(camera, Vec3(0, 1, 0), Vec3d(0, 0, 0), preset, near_plane * (1.0f + more),
                                          nullptr, &c);
            CHECK(count == (more > 1e-3f ? 4u : 0u));
        }
    }
}

TEST_CASE("The sun's tiles fill its map side by side", "[renderer][shadows]")
{
    for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
    {
        const ShadowPreset preset = ShadowPresetOf(quality);
        u32 width = 0;
        u32 height = 0;
        SunMapExtent(preset, &width, &height);
        for (u32 i = 0; i < preset.cascade_count; ++i)
        {
            const rhi::ScissorRect a = SunTile(preset, i);
            CHECK(a.width == preset.cascade_size);
            CHECK(a.height == preset.cascade_size);
            CHECK(static_cast<u32>(a.x) + a.width <= width);
            CHECK(static_cast<u32>(a.y) + a.height <= height);
            for (u32 k = 0; k < i; ++k)
            {
                const rhi::ScissorRect b = SunTile(preset, k);
                CHECK((a.x != b.x || a.y != b.y));  // same size, on one grid: apart unless the same
            }
        }
    }
}

TEST_CASE("A face of a point light is left out only when the camera sees no point of it", "[renderer][shadows]")
{
    u64 seed = 7;
    const auto next = [&seed](f32 low, f32 high)
    {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        return low + (high - low) * static_cast<f32>(seed >> 40) / 16777216.0f;
    };
    Camera camera = MakeLookAtCamera(Vec3(0, 0, 0), Vec3(0, 0, -1), Vec3(0, 1, 0));
    camera.far_plane = 50.0f;
    const Frustum frustum = Frustum::FromViewProjection(camera.ViewProjection());
    u32 unused = 0;
    u32 checked = 0;
    for (u32 i = 0; i < 400; ++i)
    {
        Light light;
        light.type = LightType::Point;
        light.position = Vec3(next(-30, 30), next(-30, 30), next(-60, 20));
        light.radius = next(0.5f, 10.0f);
        for (u32 face = 0; face < kPointShadowFaces; ++face)
        {
            unused += PointFaceSeen(frustum, light, face) ? 0u : 1u;
        }
        for (u32 k = 0; k < 200; ++k)
        {
            const Vec3 d(next(-1, 1), next(-1, 1), next(-1, 1));
            const Vec3 p = light.position + d * (light.radius / 1.7320508f);
            bool inside = true;
            for (const Plane& plane : frustum.planes)
            {
                inside = inside && plane.Distance(p) >= 0.0f;
            }
            if (inside)
            {
                ++checked;
                REQUIRE(PointFaceSeen(frustum, light, ShadowFaceOf(d)));
            }
        }
    }
    CHECK(checked > 1000);
    CHECK(unused > 500);
}
