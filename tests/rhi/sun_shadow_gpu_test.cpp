// The sun's shadows on a real device, through the scene frame: a box over a floor against a ray, under every
// anti-aliasing method; two views; shadows switched on and off; a light that casts none.
#include <catch2/catch_test_macros.hpp>

#include "sun_rig.h"

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;
using namespace sun_rig;

namespace
{

constexpr f32 kMargin = 0.08f;  // metres: the map's texels, the normal offset and the bias

bool SunHasShadows(const rhi::Device& device)
{
    return HasShadowShaders(device.Caps().shader_format);
}

void CheckAgainstRays(SunScene& with, SunScene& without, const Vec3& to_light)
{
    with.SetSun(to_light);
    without.SetSun(to_light);
    without.camera = with.camera;
    with.frame.CutHistory();  // one frame of the temporal filter is the picture without it
    without.frame.CutHistory();
    const Agreement a = CompareWithRays(with.camera, to_light, with.Draw(), without.Draw(), kMargin);
    INFO("lit " << a.lit << " shadowed " << a.shadowed << " skipped " << a.skipped << " wrong " << a.wrong);
    CHECK(a.wrong == 0);
    CHECK(a.shadowed > 100);
    CHECK(a.lit > 5000);
    CHECK(with.frame.Shadows().sun_cascades > 0);
    CHECK(without.frame.Shadows().sun_cascades == 0);
}

}  // namespace

TEST_CASE("The sun's shadow of a box is where a ray says it is", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!SunHasShadows(*device))
        {
            continue;
        }
        for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
        {
            SunScene off;
            REQUIRE(off.Create(device.Get(), ShadowQuality::Off, AntiAliasing::Off));
            SunScene on;
            REQUIRE(on.Create(device.Get(), quality, AntiAliasing::Off));
            for (const f32 height : {25.0f, 45.0f, 60.0f})
            {
                INFO("quality " << static_cast<u32>(quality) << " sun at " << height);
                CheckAgainstRays(on, off, SunAt(height));
            }
        }
    }
}

TEST_CASE("The sun casts shadows under every anti-aliasing method", "[rhi][gpu][shadows][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!SunHasShadows(*device))
        {
            continue;
        }
        for (const AntiAliasing method :
             {AntiAliasing::Smaa, AntiAliasing::Taa, AntiAliasing::Msaa2x, AntiAliasing::Msaa4x, AntiAliasing::Msaa8x})
        {
            INFO("method " << static_cast<u32>(method));
            SunScene off;
            REQUIRE(off.Create(device.Get(), ShadowQuality::Off, method));
            SunScene on;
            REQUIRE(on.Create(device.Get(), ShadowQuality::Medium, method));
            CheckAgainstRays(on, off, SunAt(45.0f));
        }
    }
}

TEST_CASE("Two views with their own cameras each have their own sun map", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!SunHasShadows(*device))
        {
            continue;
        }
        SunScene both;
        REQUIRE(both.Create(device.Get(), ShadowQuality::Low, AntiAliasing::Off));
        SunScene alone;
        REQUIRE(alone.Create(device.Get(), ShadowQuality::Low, AntiAliasing::Off));
        const Camera here = both.camera;
        Camera there = MakeLookAtCamera(Vec3(-6.0f, 7.0f, -2.0f), Vec3(0, 0, 0), Vec3(0, 1, 0));
        there.aspect = 1.0f;
        there.far_plane = 60.0f;
        for (int i = 0; i < 3; ++i)
        {
            both.camera = here;
            const Vector<u8> a = both.Draw(0);
            both.camera = there;
            const Vector<u8> b = both.Draw(1);
            alone.camera = here;
            CHECK(Same(a, alone.Draw(0)));
            alone.camera = there;
            CHECK(Same(b, alone.Draw(0)));
            CHECK_FALSE(Same(a, b));
        }
    }
}

TEST_CASE("Shadows switch on and off at run time and leave nothing behind, also over a reset", "[rhi][gpu][shadows]")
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
        if (SunHasShadows(*device))
        {
            SunScene s;
            REQUIRE(s.Create(device, ShadowQuality::Off, AntiAliasing::Off, &host, &info, &registry));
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
            for (int i = 0; i < 4; ++i)
            {
                set(ShadowQuality::Off);
                CHECK(Same(s.Draw(), plain));
                set(ShadowQuality::Medium);
                CHECK(Same(s.Draw(), shadowed));
            }
            CHECK(device->Resources().buffers == on.buffers);
            CHECK(device->Resources().textures == on.textures);
            CHECK(device->Resources().pipelines == on.pipelines);
            registry.OnDeviceReleasing(0);
            REQUIRE(registry.OnDeviceCreated(device, 1));
            CHECK(Same(s.Draw(), shadowed));
            CHECK(device->Resources().buffers == on.buffers);
            CHECK(device->Resources().pipelines == on.pipelines);
            CHECK(device->Resources().samplers == on.samplers);
        }
        host.Destroy();
    }
}

TEST_CASE("A sun, an object or a distance that rules shadows out gives the picture without them", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!SunHasShadows(*device))
        {
            continue;
        }
        SunScene off;
        REQUIRE(off.Create(device.Get(), ShadowQuality::Off, AntiAliasing::Off));
        const Vector<u8> plain = off.Draw();
        SunScene s;
        REQUIRE(s.Create(device.Get(), ShadowQuality::Medium, AntiAliasing::Off));
        const Vector<u8> shadowed = s.Draw();
        CHECK_FALSE(Same(plain, shadowed));
        Light light = *s.scene.FindLight(s.sun);
        light.casts_shadows = false;
        s.scene.SetLight(s.sun, light);
        CHECK(Same(s.Draw(), plain));
        light.casts_shadows = true;
        s.scene.SetLight(s.sun, light);
        CHECK(Same(s.Draw(), shadowed));
        // Far from the box everything ends: the shadow distance is the camera's near side plus a little.
        Camera near = s.camera;
        s.camera.position = s.camera.position - s.camera.Forward() * 20.0f;
        off.camera = s.camera;
        const Vector<u8> far_shadowed = s.Draw();
        const Vector<u8> far_plain = off.Draw();
        CHECK_FALSE(Same(far_shadowed, far_plain));
        RenderSettings settings = s.frame.GetRenderer()->Settings();
        settings.SetFloat(renderer::settings::kShadowDistance, 10.0f);
        REQUIRE(s.frame.GetRenderer()->ApplySettings(settings).ok);
        CHECK(Same(s.Draw(), far_plain));
        s.camera = near;
        // Of two suns the first has the map; the other lights everything.
        Light second = light;
        second.direction = SunAt(75.0f);
        s.scene.AddLight(second);
        s.Draw();
        CHECK(s.frame.Shadows().suns_without_map == 1);
    }
}
