// Spot lights' shadows on a real device, through the scene frame: a box under a spot light against a ray, two lights
// whose tiles are neighbours in the atlas, and the atlas over switches and a device reset.
#include <catch2/catch_test_macros.hpp>

#include "sun_rig.h"

namespace spot_shadow_test
{

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;
using namespace sun_rig;

// How far in metres the box may seem out of place: the map's texels, the normal offset and the bias. A wide cone's
// texels are large (at 77 degrees and 256 texels, a quarter of a metre at the box).
constexpr f32 kNarrowMargin = 0.1f;
constexpr f32 kWideMargin = 0.35f;

Light SpotAt(const Vec3& position, const Vec3& toward, f32 cone, f32 radius)
{
    Light light;
    light.type = LightType::Spot;
    light.position = position;
    light.direction = (position - toward).Normalized();  // toward the light, as for the sun
    light.radius = radius;
    light.intensity = 60.0f;
    light.inner_cone = cone * 0.9f;
    light.outer_cone = cone;
    return light;
}

// The sun rig with its sun switched off, so only the spot lights are seen.
bool CreateDark(SunScene& s, rhi::Device* device, ShadowQuality quality, rhi::DeviceHost* host = nullptr,
                const rhi::DeviceCreateInfo* info = nullptr, DeviceResources* registry = nullptr)
{
    if (!s.Create(device, quality, AntiAliasing::Off, host, info, registry))
    {
        return false;
    }
    s.scene.RemoveLight(s.sun);
    return true;
}

void SetCasts(SunScene& s, LightId id, bool casts)
{
    Light light = *s.scene.FindLight(id);
    light.casts_shadows = casts;
    s.scene.SetLight(id, light);
}

// Compares the picture with shadows with the one without: black where the box is between the surface and the light.
void CheckSpotAgainstRays(SunScene& s, LightId id, f32 margin)
{
    const Vec3 light = s.scene.FindLight(id)->position;
    SetCasts(s, id, false);
    const Vector<u8> without = s.Draw();
    SetCasts(s, id, true);
    const Vector<u8> with = s.Draw();
    CHECK(s.frame.Shadows().atlas_lights == 1);
    Vector<Reach> reach;
    for (u32 i = 0; i < kSunSize * kSunSize; ++i)
    {
        const f32 x = static_cast<f32>(i % kSunSize) + 0.5f;
        const f32 y = static_cast<f32>(i / kSunSize) + 0.5f;
        const f32 size = static_cast<f32>(kSunSize);
        const Vec4 far = s.camera.InverseViewProjection() *
                         Vec4(2.0f * x / size - 1.0f, 2.0f * y / size - 1.0f, 1.0f, 1.0f);
        const Vec3 ray = (Vec3(far.x / far.w, far.y / far.w, far.z / far.w) - s.camera.position).Normalized();
        Vec3 face;
        const f32 on_box = HitBox(s.camera.position, ray, 0.0f, &face);
        if (on_box >= 0.0f)  // the box is convex: it cannot be between its own lit face and the light
        {
            const Vec3 p = s.camera.position + ray * on_box;
            reach.Push(face.Dot((light - p).Normalized()) > 0.02f ? Reach::Lit : Reach::Edge);
            continue;
        }
        const Vec3 p = s.camera.position + ray * (-s.camera.position.y / ray.y);
        if (ray.y >= 0.0f || Abs(p.x) > kFloorHalf || Abs(p.z) > kFloorHalf)
        {
            reach.Push(Reach::Nothing);
            continue;
        }
        const Vec3 to = (light - p).Normalized();
        const bool grown = HitBox(p, to, margin, &face) >= 0.0f;
        const bool shrunk = HitBox(p, to, -margin, &face) >= 0.0f;
        reach.Push(grown != shrunk ? Reach::Edge : shrunk ? Reach::Shadowed : Reach::Lit);
    }
    u32 lit = 0;
    u32 shadowed = 0;
    u32 wrong = 0;
    for (u32 y = 2; y + 2 < kSunSize; ++y)
    {
        for (u32 x = 2; x + 2 < kSunSize; ++x)
        {
            const usize at = static_cast<usize>(y) * kSunSize + x;
            bool same = reach[at] != Reach::Edge;
            for (usize i = 0; i < 25; ++i)
            {
                same = same && reach[at + (i / 5) * kSunSize + i % 5 - 2 * kSunSize - 2] == reach[at];
            }
            if (!same || without[at] < 10)  // outside the cone or too dim to tell
            {
                continue;
            }
            if (reach[at] == Reach::Shadowed)
            {
                ++shadowed;
                wrong += with[at] > 1 ? 1u : 0u;
                continue;
            }
            lit += reach[at] == Reach::Lit ? 1u : 0u;
            wrong += Abs(static_cast<i32>(with[at]) - static_cast<i32>(without[at])) > 1 ? 1u : 0u;
        }
    }
    INFO("lit " << lit << " shadowed " << shadowed << " wrong " << wrong);
    CHECK(wrong == 0);
    CHECK(shadowed > 100);
    CHECK(lit > 2000);
}

TEST_CASE("A spot light's shadow of a box is where a ray says it is", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
        {
            SunScene s;
            REQUIRE(CreateDark(s, device.Get(), quality));
            const LightId narrow = s.scene.AddLight(
                SpotAt(Vec3(-3.0f, 6.0f, -2.0f), Vec3(0.5f, 0, 0.5f), 0.65f, 20.0f));
            {
                INFO("quality " << static_cast<u32>(quality) << " narrow");
                CheckSpotAgainstRays(s, narrow, kNarrowMargin);
            }
            s.scene.RemoveLight(narrow);
            const LightId wide = s.scene.AddLight(SpotAt(Vec3(-2.5f, 4.0f, -1.5f), Vec3(0, 0, 0), 1.35f, 20.0f));
            INFO("quality " << static_cast<u32>(quality) << " wide");
            CheckSpotAgainstRays(s, wide, kWideMargin);
        }
    }
}

TEST_CASE("Spot lights in neighbouring tiles do not bleed into each other", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        SunScene s;
        REQUIRE(CreateDark(s, device.Get(), ShadowQuality::Low));
        // A wide light over the box: the floor is lit out to the edge of its cone, so samples reach its tile's edges.
        const LightId lamp = s.scene.AddLight(SpotAt(Vec3(-1.0f, 3.0f, -0.5f), Vec3(0, 0, 0), 1.35f, 20.0f));
        const Vector<u8> alone = s.Draw();
        // A second light off to the side, shining into a block just in front of it: its whole tile is near depth.
        RenderObjectDesc block;
        block.mesh = &s.cube;
        block.material = s.material.index;
        block.transform = ModelMatrix(Vec3(30.0f, 1.0f, 0.0f), 2.0f, 0.0f);
        const ObjectId blocker = s.scene.AddObject(block);
        const LightId walled = s.scene.AddLight(SpotAt(Vec3(28.8f, 1.0f, 0.0f), Vec3(31.0f, 1.0f, 0.0f), 0.7f, 26.0f));
        const Vector<u8> both = s.Draw();
        CHECK(s.frame.Shadows().atlas_lights == 2);
        CHECK(Same(alone, both));
        s.scene.RemoveLight(walled);
        s.scene.RemoveObject(blocker);
        CHECK(Same(s.Draw(), alone));
        SetCasts(s, lamp, false);
        CHECK_FALSE(Same(s.Draw(), alone));
        CHECK(s.frame.Shadows().atlas_lights == 0);
    }
}

TEST_CASE("The spot lights' atlas survives switches, a change of preset and a reset", "[rhi][gpu][shadows]")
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
        if (HasShadowShaders(device->Caps().shader_format))
        {
            SunScene s;
            REQUIRE(CreateDark(s, device, ShadowQuality::Off, &host, &info, &registry));
            s.scene.AddLight(SpotAt(Vec3(-3.0f, 6.0f, -2.0f), Vec3(0.5f, 0, 0.5f), 0.65f, 20.0f));
            const auto set = [&s](ShadowQuality quality)
            {
                RenderSettings settings = s.frame.GetRenderer()->Settings();
                settings.SetEnum(renderer::settings::kShadows, static_cast<u32>(quality));
                REQUIRE(s.frame.GetRenderer()->ApplySettings(settings).ok);
            };
            const Vector<u8> plain = s.Draw();
            set(ShadowQuality::Medium);
            const Vector<u8> shadowed = s.Draw();
            CHECK_FALSE(Same(plain, shadowed));
            const rhi::ResourceCounts on = device->Resources();
            for (int i = 0; i < 3; ++i)
            {
                set(ShadowQuality::Off);
                CHECK(Same(s.Draw(), plain));
                set(ShadowQuality::High);
                CHECK_FALSE(Same(s.Draw(), plain));
                set(ShadowQuality::Medium);
                CHECK(Same(s.Draw(), shadowed));
            }
            CHECK(device->Resources().textures == on.textures);
            CHECK(device->Resources().buffers == on.buffers);
            CHECK(device->Resources().pipelines == on.pipelines);
            registry.OnDeviceReleasing(0);
            REQUIRE(registry.OnDeviceCreated(device, 1));
            CHECK(Same(s.Draw(), shadowed));
            CHECK(device->Resources().textures == on.textures);
            CHECK(device->Resources().buffers == on.buffers);
            CHECK(device->Resources().pipelines == on.pipelines);
            CHECK(device->Resources().samplers == on.samplers);
        }
        host.Destroy();
    }
}

}  // namespace spot_shadow_test
