// The shadow presets' bias on a real device: a lit plane at any tilt is not in its own shadow, and the shadow of a thin
// wall starts at its foot, with the same constants, whether a driver counts the constant bias in single or in double
// steps of the 16-bit depth. Then the same through the scene frame, in every cascade, and that a shadow's edge stays
// where it is while the camera moves.
#include <catch2/catch_test_macros.hpp>

#include "../renderer/shadow_rig.h"
#include "sun_rig.h"

using namespace vse;
using namespace vse::renderer;
using namespace sun_rig;

namespace
{

constexpr ShadowQuality kQualities[] = {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High};
constexpr f32 kTilts[] = {0.0f, 15.0f, 30.0f, 45.0f, 60.0f, 70.0f, 80.0f, 85.0f};
constexpr f32 kDegrees = 0.017453293f;
// How far from the foot of a wall more than half of the light may come through, in texels of the map.
constexpr f32 kMaxGap = 1.25f;

bool HasShadows(const rhi::Device& device)
{
    return HasShadowShaders(device.Caps().shader_format);
}

// The columns of a frame whose Y axis is `up`, which turns the plane mesh to face it.
Mat4 Facing(const Vec3& up, const Vec3& across, const Vec3& position, f32 scale)
{
    const Vec3 x = across.Normalized();
    const Vec3 z = x.Cross(up).Normalized();
    return Mat4::FromColumns(Vec4(x * scale, 0), Vec4(up * scale, 0), Vec4(z * scale, 0), Vec4(position, 1));
}

// One tile of a preset's size, seen by the sun over a sphere, and its texels.
struct BiasScene
{
    shadow_rig::ShadowRig rig;
    MeshData data;
    GpuMesh plane;
    ShadowPreset preset;
    ShadowView view;
    ShadowViewData lookup;
    Vec3 to_light = Vec3(0.3f, 1.0f, 0.2f).Normalized();
    Vec3 right;  // the map's axes in the scene
    Vec3 down;
    Vector<f32> depths;

    void Create(rhi::Device* device, ShadowQuality quality)
    {
        preset = ShadowPresetOf(quality);
        rig.width = preset.cascade_size;
        rig.height = preset.cascade_size;
        rig.slope = preset.depth_bias_slope;
        rig.Create(device, rhi::Format::D16_UNorm);
        REQUIRE(MakePlaneMesh(2.0f, 2.0f, 1, 1, &data) == nullptr);
        REQUIRE(plane.Create(device, data, "plane"));
        rig.Ready({&plane});
    }
    // Looks at a sphere around the origin.
    void Aim(f32 radius)
    {
        SunViewDesc desc;
        desc.sphere.radius = radius;
        desc.to_light = to_light;
        desc.tile_size = preset.cascade_size;
        desc.border = ShadowBorder(preset);
        view = SunShadowView(desc);
        const rhi::ScissorRect tile{0, 0, preset.cascade_size, preset.cascade_size};
        lookup = MakeShadowViewData(view, tile, preset.cascade_size, preset.cascade_size, preset);
        const Mat4& m = view.view_projection;
        right = Vec3(m.col[0].x, m.col[1].x, m.col[2].x).Normalized();
        down = Vec3(m.col[0].y, m.col[1].y, m.col[2].y).Normalized();
    }
    // Draws one plane without the constant bias, which `Lit` adds in steps of its own choice.
    void Draw(const Mat4& transform)
    {
        RenderScene scene(RenderSceneDesc{});
        scene.AddObject(shadow_rig::Object(plane, rig.plain, transform));
        const ShadowTile tile{0, rhi::ScissorRect{0, 0, preset.cascade_size, preset.cascade_size}};
        rig.Draw(scene, vse::Span<const ShadowView>(&view, 1), vse::Span<const ShadowTile>(&tile, 1), false);
        depths = rig.Read();
    }
    // The light at a point when the driver's step for a constant bias of 1 is `step` steps of the format. Adding whole
    // steps before or after the depth is rounded is the same.
    f32 Lit(const Vec3& world, const Vec3& normal, u32 step)
    {
        ShadowViewData moved = lookup;
        const f32 bias = static_cast<f32>(preset.depth_bias) * static_cast<f32>(step) / 65535.0f;
        // Nearer the light by the bias, instead of every texel farther.
        moved.to_map.col[3].z -= bias;
        const ShadowTexels map{vse::Span<const f32>(depths.Data(), depths.Size()), preset.cascade_size,
                               preset.cascade_size};
        return ShadowCompare(map, moved, world, normal);
    }
};

}  // namespace

TEST_CASE("No tilt puts a plane in its own shadow, with single or double steps of the bias", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        for (const ShadowQuality quality : kQualities)
        {
            BiasScene s;
            s.Create(device.Get(), quality);
            u32 turn = 0;
            for (const f32 radius : {4.0f, 120.0f})
            {
                s.Aim(radius);
                for (const f32 tilt : kTilts)
                {
                    // Along the map's rows, along its diagonal (the longest way to a texel's corner) and between.
                    const f32 way = Array<f32, 3>{45.0f, 0.0f, 20.0f}[turn++ % 3] * kDegrees;
                    const Vec3 lean = s.right * Cos(way) + s.down * Sin(way);
                    const Vec3 normal = s.to_light * Cos(tilt * kDegrees) + lean * Sin(tilt * kDegrees);
                    const Vec3 across = normal.Cross(tilt > 0.0f ? s.to_light : s.right).Normalized();
                    const Vec3 along = across.Cross(normal);
                    s.Draw(Facing(normal, across, Vec3(0, 0, 0), 30.0f * radius));
                    for (const u32 step : {1u, 2u})
                    {
                        u32 dark = 0;
                        f32 least = 1.0f;
                        for (i32 i = 0; i < 4096; ++i)
                        {
                            // Over many texels, at every place within one.
                            const f32 a = static_cast<f32>(i % 64) * 0.0137f - 0.43f;
                            const f32 b = static_cast<f32>(i / 64) * 0.0129f - 0.41f;
                            const f32 lit = s.Lit((across * a + along * b) * radius, normal, step);
                            dark += lit < 0.996f ? 1u : 0u;
                            least = FMin(least, lit);
                        }
                        INFO("quality " << static_cast<u32>(quality) << " radius " << radius << " tilt " << tilt
                                        << " way " << way << " step " << step << " least " << least);
                        CHECK(dark == 0);
                    }
                }
            }
        }
    }
}

TEST_CASE("A thin wall's shadow starts at its foot, with single or double steps of the bias", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        for (const ShadowQuality quality : kQualities)
        {
            BiasScene s;
            s.Create(device.Get(), quality);
            for (const f32 radius : {4.0f, 120.0f})
            {
                for (const f32 height : {20.0f, 45.0f, 70.0f})
                {
                    const f32 up = height * kDegrees;
                    s.to_light = Vec3(Cos(up) * 0.8f, Sin(up), Cos(up) * 0.6f);
                    s.Aim(radius);
                    // The wall faces the sun's side: a plane of 2 by 2 half radii standing on y = 0.
                    const Vec3 face(0.8f, 0.0f, 0.6f);
                    const Vec3 across(0.6f, 0.0f, -0.8f);
                    const f32 half = 0.5f * radius;
                    s.Draw(Facing(face, across, Vec3(0, half, 0), half));
                    const f32 texel = s.view.texel_size;
                    for (const u32 step : {1u, 2u})
                    {
                        f32 gap = 0.0f;
                        for (i32 along = -20; along <= 20; ++along)
                        {
                            const Vec3 foot = across * (static_cast<f32>(along) * 0.017f * radius);
                            for (i32 i = 1; i < 120; ++i)
                            {
                                const f32 behind = static_cast<f32>(i) * 0.05f;
                                const f32 lit = s.Lit(foot - face * (behind * texel), Vec3(0, 1, 0), step);
                                gap = lit > 0.5f ? FMax(gap, behind) : gap;
                            }
                        }
                        INFO("quality " << static_cast<u32>(quality) << " radius " << radius << " sun at " << height
                                        << " step " << step << " gap " << gap << " texels");
                        CHECK(gap <= kMaxGap);
                    }
                }
            }
        }
    }
}

namespace
{

// The part of the sun's light that reaches each pixel's surface in `with`, given the same picture without shadows.
bool Darker(u8 with, u8 without)
{
    return static_cast<i32>(without) - static_cast<i32>(with) > 1;
}

// A camera 3 m above a large floor, looking along it, all turned together by a rotation given as its columns.
struct Turned
{
    Vec3 x{1, 0, 0};
    Vec3 y{0, 1, 0};
    Vec3 z{0, 0, 1};

    explicit Turned(const Vec3& axis, f32 angle)
    {
        const Vec3 a = axis.Normalized();
        const auto turn = [&](const Vec3& v)
        { return v * Cos(angle) + a.Cross(v) * Sin(angle) + a * (a.Dot(v) * (1.0f - Cos(angle))); };
        x = turn(x);
        y = turn(y);
        z = turn(z);
    }
    Vec3 operator()(f32 a, f32 b, f32 c) const { return x * a + y * b + z * c; }
};

constexpr f32 kFarFloor = 25.0f;  // the floor mesh grown to 400 m

void LookAlongFloor(SunScene* s, const Turned& t)
{
    s->camera = MakeLookAtCamera(t(0, 3.0f, 0), t(0, 2.0f, -3.0f), t.y);
    s->camera.aspect = 1.0f;
    s->camera.far_plane = 120.0f;
    s->scene.SetTransform(s->ground, Facing(t.y, t.x, Vec3(0, 0, 0), kFarFloor));
}

// Where the ray through a pixel meets the plane through the origin that faces `up`: the distance along the camera's
// axis, or 0.
f32 AlongAt(const Camera& camera, const Mat4& to_scene, const Vec3& up, u32 x, u32 y)
{
    const f32 size = static_cast<f32>(kSunSize);
    const Vec4 far = to_scene * Vec4((static_cast<f32>(x) + 0.5f) / size * 2.0f - 1.0f,
                                     (static_cast<f32>(y) + 0.5f) / size * 2.0f - 1.0f, 1.0f, 1.0f);
    const Vec3 ray = Vec3(far.x / far.w, far.y / far.w, far.z / far.w) - camera.position;
    const f32 fall = ray.Dot(up);
    return fall < 0.0f ? ray.Dot(camera.Forward()) * (-camera.position.Dot(up) / fall) : 0.0f;
}

}  // namespace

TEST_CASE("A floor in every cascade is as bright as without shadows, whatever the sun's height", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        SunScene off;
        REQUIRE(off.Create(device.Get(), ShadowQuality::Off, AntiAliasing::Off));
        off.scene.RemoveObject(off.box);
        const Turned turns[] = {Turned(Vec3(0, 1, 0), 0.0f), Turned(Vec3(1, 0.4f, 0.2f), 0.7f),
                                Turned(Vec3(-0.3f, 0.2f, 1), 1.9f)};
        for (const ShadowQuality quality : kQualities)
        {
            SunScene on;
            REQUIRE(on.Create(device.Get(), quality, AntiAliasing::Off));
            on.scene.RemoveObject(on.box);
            u32 turn = 0;
            for (const f32 tilt : kTilts)
            {
                const Turned& t = turns[turn % 3];
                const f32 way = static_cast<f32>(turn++) * 50.0f * kDegrees;
                LookAlongFloor(&on, t);
                LookAlongFloor(&off, t);
                Light light = *on.scene.FindLight(on.sun);
                light.direction = t(Sin(tilt * kDegrees) * Cos(way), Cos(tilt * kDegrees),
                                    Sin(tilt * kDegrees) * Sin(way));
                light.intensity = 0.6f / Cos(tilt * kDegrees);  // the floor's brightness stays
                on.scene.SetLight(on.sun, light);
                off.scene.SetLight(off.sun, light);
                const Vector<u8> with = on.Draw();
                const Vector<u8> without = off.Draw();

                Array<ShadowCascade, kMaxShadowCascades> cascades;
                const ShadowPreset preset = ShadowPresetOf(quality);
                const u32 count = SunCascades(on.camera, light.direction, Vec3d(0, 0, 0), preset, 80.0f, nullptr,
                                              &cascades);
                REQUIRE(count == preset.cascade_count);
                const Mat4 to_scene = on.camera.InverseViewProjection();
                Array<u32, kMaxShadowCascades> seen{};
                u32 dark = 0;
                u32 dim = 0;
                for (u32 y = 0; y < kSunSize; ++y)
                {
                    for (u32 x = 0; x < kSunSize; ++x)
                    {
                        const f32 along = AlongAt(on.camera, to_scene, t.y, x, y);
                        if (along <= 0.0f || along > 100.0f)
                        {
                            continue;
                        }
                        const usize at = static_cast<usize>(y) * kSunSize + x;
                        dim += without[at] < 100 ? 1u : 0u;
                        dark += Darker(with[at], without[at]) ? 1u : 0u;
                        for (u32 i = 0; i < count; ++i)
                        {
                            if (along < cascades[i].far_distance)
                            {
                                ++seen[i];
                                break;
                            }
                        }
                    }
                }
                INFO("quality " << static_cast<u32>(quality) << " tilt " << tilt << " dark " << dark);
                CHECK(dark == 0);
                CHECK(dim == 0);
                for (u32 i = 0; i < count; ++i)
                {
                    INFO("cascade " << i << " ends at " << cascades[i].far_distance);
                    CHECK(seen[i] > 150);
                }
            }
        }
    }
}

TEST_CASE("A shadow's edge stays where it is while the camera and the origin move", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        constexpr f32 kHeight = 6.0f;
        constexpr i32 kSize = static_cast<i32>(kSunSize);
        for (const ShadowQuality quality : kQualities)
        {
            INFO("quality " << static_cast<u32>(quality));
            SunScene s;
            REQUIRE(s.Create(device.Get(), quality, AntiAliasing::Off));
            s.SetSun(SunAt(40.0f));
            const f32 fov = s.camera.fov_y;
            const f32 pixel = 2.0f * kHeight * Tan(0.5f * fov) / static_cast<f32>(kSize);
            // Straight down, `across` and `down` pixels from the first place; `up` is the picture's upper side.
            const auto look = [&](i32 across, i32 down, const Vec3& up, const Vec3& origin)
            {
                const Vec3 place = Vec3(1.2f + static_cast<f32>(across) * pixel, kHeight,
                                        0.9f + static_cast<f32>(down) * pixel) -
                                   origin;
                s.camera = MakeLookAtCamera(place, place - Vec3(0, 1, 0), up);
                s.camera.aspect = 1.0f;
                s.camera.far_plane = 60.0f;
            };
            const Vec3 north(0, 0, -1);
            const Vec3 zero(0, 0, 0);
            look(0, 0, north, zero);
            const Vector<u8> first = s.Draw();
            const auto sees_box = [&](i32 x, i32 y)
            {
                const Vec3 floor((static_cast<f32>(x) + 0.5f - 0.5f * static_cast<f32>(kSize)) * pixel + 1.2f, 0.0f,
                                 (static_cast<f32>(y) + 0.5f - 0.5f * static_cast<f32>(kSize)) * pixel + 0.9f);
                Vec3 face;
                return [=](const Vec3& eye) mutable
                { return HitBox(eye, (floor - eye).Normalized(), 0.05f, &face) >= 0.0f; };
            };
            u32 edge = 0;
            for (const u8 level : first)
            {
                edge += level > 10 && level < 100 ? 1u : 0u;
            }
            CHECK(edge > 20);
            const Vec3 eye(1.2f, kHeight, 0.9f);
            // Moves that are no whole number of texels in any preset.
            const i32 moves[][2] = {{1, 0}, {0, 1}, {2, -1}, {-3, 5}, {17, 11}};
            for (const auto& move : moves)
            {
                look(move[0], move[1], north, zero);
                const Vec3 other = s.camera.position;
                const Vector<u8> moved = s.Draw();
                i32 worst = 0;
                u32 compared = 0;
                for (i32 y = 20; y < kSize - 20; ++y)
                {
                    for (i32 x = 20; x < kSize - 20; ++x)
                    {
                        auto box = sees_box(x, y);
                        if (box(eye) || box(other))
                        {
                            continue;
                        }
                        const usize here = static_cast<usize>(y * kSize + x);
                        const usize there = static_cast<usize>((y - move[1]) * kSize + x - move[0]);
                        worst = Max(worst, Abs(static_cast<i32>(first[here]) - static_cast<i32>(moved[there])));
                        ++compared;
                    }
                }
                INFO("moved by " << move[0] << ", " << move[1] << " pixels of " << pixel << " m: worst " << worst);
                CHECK(compared > 10000);
                CHECK(worst <= 3);
            }
            // A quarter turn about the camera's axis turns the picture.
            look(0, 0, Vec3(1, 0, 0), zero);
            const Vector<u8> turned = s.Draw();
            i32 worst = 0;
            for (i32 y = 0; y < kSize; ++y)
            {
                for (i32 x = 0; x < kSize; ++x)
                {
                    const usize there = static_cast<usize>((kSize - 1 - x) * kSize + y);
                    worst = Max(worst, Abs(static_cast<i32>(first[static_cast<usize>(y * kSize + x)]) -
                                           static_cast<i32>(turned[there])));
                }
            }
            INFO("turned: worst " << worst);
            CHECK(worst <= 3);
            // The origin moves, and with it everything in the scene: the same place of the world.
            const Vec3 origin(16.37f, 0.0f, -9.21f);
            s.scene.SetRenderOrigin(Vec3d(origin));
            s.scene.SetTransform(s.ground, Mat4::FromColumns(Vec4(1, 0, 0, 0), Vec4(0, 1, 0, 0), Vec4(0, 0, 1, 0),
                                                             Vec4(origin * -1.0f, 1)));
            s.scene.SetTransform(s.box, ModelMatrix(Vec3(0, kBoxHalf, 0) - origin, 2.0f * kBoxHalf, kBoxTurn));
            look(0, 0, north, origin);
            const Vector<u8> elsewhere = s.Draw();
            u32 off = 0;
            for (usize i = 0; i < first.Size(); ++i)
            {
                off += Abs(static_cast<i32>(first[i]) - static_cast<i32>(elsewhere[i])) > 3 ? 1u : 0u;
            }
            INFO("another origin: " << off << " pixels differ");
            CHECK(off <= 4);  // the box's own outline may round differently
        }
    }
}

TEST_CASE("The shadow layer shows each cascade in its color and the map in a corner", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        constexpr int kLayer = static_cast<int>(GBufferLayer::Shadows);
        for (const ShadowQuality quality : kQualities)
        {
            INFO("quality " << static_cast<u32>(quality));
            SunScene s;
            REQUIRE(s.Create(device.Get(), HasShadows(*device) ? quality : ShadowQuality::Off, AntiAliasing::Off,
                             nullptr, nullptr, nullptr, kLayer));
            if (!HasShadows(*device))
            {
                continue;
            }
            const Turned level(Vec3(0, 1, 0), 0.0f);
            LookAlongFloor(&s, level);
            const Vec3 ahead(0, 0, -7.0f);  // the box stands in the picture
            s.scene.SetTransform(s.box, ModelMatrix(ahead + Vec3(0, kBoxHalf, 0), 2.0f * kBoxHalf, kBoxTurn));
            const Vector<u8> red = s.Draw(0, 0);
            const Vector<u8> green = s.Draw(0, 1);
            const Vector<u8> blue = s.Draw(0, 2);
            const u32 count = ShadowPresetOf(quality).cascade_count;
            Array<ShadowCascade, kMaxShadowCascades> cascades;
            REQUIRE(SunCascades(s.camera, SunAt(45.0f), Vec3d(0, 0, 0), ShadowPresetOf(quality), 80.0f, nullptr,
                                &cascades) == count);
            const u32 corner_top = kSunSize - (count > 2 ? 64u : 32u);
            const Mat4 to_scene = s.camera.InverseViewProjection();
            Array<u32, kMaxShadowCascades + 1> seen{};
            u32 bright = 0;
            u32 dark = 0;
            u32 wrong = 0;
            for (u32 y = 0; y < kSunSize; ++y)
            {
                for (u32 x = 0; x < kSunSize; ++x)
                {
                    const usize at = static_cast<usize>(y) * kSunSize + x;
                    const i32 r = red[at];
                    const i32 g = green[at];
                    const i32 b = blue[at];
                    if (y >= corner_top && x < 64)
                    {
                        wrong += r != g || g != b ? 1u : 0u;  // the map, in greys
                        continue;
                    }
                    const f32 along = AlongAt(s.camera, to_scene, Vec3(0, 1, 0), x, y);
                    u32 cascade = 0;
                    while (cascade < count && along >= cascades[cascade].far_distance)
                    {
                        ++cascade;
                    }
                    bool near_end = along <= 0.0f || along > 100.0f;
                    for (u32 i = 0; i < count; ++i)
                    {
                        near_end = near_end || Abs(along - cascades[i].far_distance) < 0.01f * along;
                    }
                    Vec3 face;
                    const Vec4 far = to_scene * Vec4((static_cast<f32>(x) + 0.5f) / 96.0f - 1.0f,
                                                     (static_cast<f32>(y) + 0.5f) / 96.0f - 1.0f, 1.0f, 1.0f);
                    const Vec3 ray = Vec3(far.x / far.w, far.y / far.w, far.z / far.w) - s.camera.position;
                    if (near_end || HitBox(s.camera.position - ahead, ray.Normalized(), 0.05f, &face) >= 0.0f)
                    {
                        continue;
                    }
                    ++seen[cascade];
                    bright += Max(r, Max(g, b)) > 250 ? 1u : 0u;
                    dark += Max(r, Max(g, b)) < 115 ? 1u : 0u;
                    const bool ok = cascade == count ? r == g && g == b
                                    : cascade == 0   ? r > g + 20 && g == b
                                    : cascade == 1   ? g > r + 20 && r == b
                                    : cascade == 2   ? b > r + 20 && r == g
                                                     : r == g && r > b + 20;
                    wrong += ok ? 0u : 1u;
                }
            }
            INFO("wrong " << wrong << " bright " << bright << " dark " << dark);
            CHECK(wrong == 0);
            CHECK(bright > 5000);
            CHECK(dark > 50);  // the box's shadow
            for (u32 i = 0; i <= count; ++i)
            {
                INFO("cascade " << i);
                CHECK(seen[i] > 100);
            }
            // The small floor leaves the first tile's corners empty, and the box is nearer the sun than the floor.
            s.scene.SetTransform(s.ground, Mat4::Identity());
            const Vector<u8> map = s.Draw();
            u32 white = 0;
            u32 grey = 0;
            for (u32 y = corner_top; y < kSunSize; ++y)
            {
                for (u32 x = 0; x < 64; ++x)
                {
                    const u8 depth = map[static_cast<usize>(y) * kSunSize + x];
                    white += depth == 255 ? 1u : 0u;
                    grey += depth > 0 && depth < 250 ? 1u : 0u;
                }
            }
            CHECK(white > 100);
            CHECK(grey > 20);
            // Without a light that casts there is nothing to show.
            Light light = *s.scene.FindLight(s.sun);
            light.casts_shadows = false;
            s.scene.SetLight(s.sun, light);
            for (const u8 level_of : s.Draw())
            {
                wrong += level_of != 0 ? 1u : 0u;
            }
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("The shadow layer survives a device reset and leaves nothing behind", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        DeviceResources registry;
        rhi::DeviceHost host;
        host.AddObserver(&registry, 0);
        rhi::DeviceCreateInfo info;
        info.backend = backend;
        info.validation = rhi::ValidationSetting::On;
        info.pipeline_cache = false;
        if (!host.Create(info, rhi::SwapchainDesc{}))
        {
            if (gpu_test::GpuRequired())
            {
                FAIL("ENGINE_RHI_REQUIRE_GPU=1 but no " << gpu_test::BackendTag(backend) << " device");
            }
            continue;
        }
        rhi::Device* device = host.GetDevice();
        if (HasShadows(*device))
        {
            SunScene s;
            REQUIRE(s.Create(device, ShadowQuality::Medium, AntiAliasing::Off, &host, &info, &registry,
                             static_cast<int>(GBufferLayer::Shadows)));
            const Vector<u8> before = s.Draw();
            const rhi::ResourceCounts counts = device->Resources();
            for (u32 round = 1; round < 3; ++round)
            {
                registry.OnDeviceReleasing(0);
                REQUIRE(registry.OnDeviceCreated(device, round));
                const Vector<u8> after = s.Draw();
                REQUIRE(after.Size() == before.Size());
                CHECK(MemCompare(after.Data(), before.Data(), before.Size()) == 0);
                const rhi::ResourceCounts now = device->Resources();
                CHECK(now.shaders == counts.shaders);
                CHECK(now.pipelines == counts.pipelines);
                CHECK(now.samplers == counts.samplers);
                CHECK(now.bind_group_layouts == counts.bind_group_layouts);
                CHECK(now.buffers == counts.buffers);
            }
        }
        host.Destroy();
        CHECK(host.LeakedObjects() == 0);
    }
}
