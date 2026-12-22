// Multisampling on a real device, through the scene frame: edges get in-between values, the inside of a face does not
// change, also under lights, against the sky and for light far above white, and switching the method, the render scale
// or the device keeps the object counts.
#include <catch2/catch_test_macros.hpp>

#include "edge_rig.h"
#include "renderer/sky.h"

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;
using namespace edge_rig;

namespace
{

u8 Highest(const Vector<u8>& red)
{
    u8 high = 0;
    for (const u8 v : red)
    {
        high = v > high ? v : high;
    }
    return high;
}

// Pixels clearly between black and `high`.
u32 Between(const Vector<u8>& red, u8 high)
{
    u32 count = 0;
    for (const u8 v : red)
    {
        count += v > high / 8 && static_cast<i32>(v) < static_cast<i32>(high) - high / 8 ? 1u : 0u;
    }
    return count;
}

// Every pixel whose 3 x 3 neighbourhood is flat in `plain` is the same in `smooth`.
u32 FlatDifferences(const Vector<u8>& plain, const Vector<u8>& smooth)
{
    u32 wrong = 0;
    for (u32 y = 1; y + 1 < kEdgeSize; ++y)
    {
        for (u32 x = 1; x + 1 < kEdgeSize; ++x)
        {
            const i32 centre = plain[static_cast<usize>(y) * kEdgeSize + x];
            bool flat = true;
            for (u32 dy = 0; dy < 3; ++dy)
            {
                for (u32 dx = 0; dx < 3; ++dx)
                {
                    flat = flat && Abs(plain[static_cast<usize>(y + dy - 1) * kEdgeSize + x + dx - 1] - centre) <= 2;
                }
            }
            wrong += flat && Abs(smooth[static_cast<usize>(y) * kEdgeSize + x] - centre) > 2 ? 1u : 0u;
        }
    }
    return wrong;
}

const AntiAliasing kMultisampled[] = {AntiAliasing::Msaa2x, AntiAliasing::Msaa4x, AntiAliasing::Msaa8x};

}  // namespace

TEST_CASE("Multisampling smooths edges and leaves the inside of faces alone", "[rhi][gpu][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        for (const AntiAliasing method : kMultisampled)
        {
            if ((device->Caps().sample_counts & SamplesOf(method)) == 0)
            {
                continue;
            }
            // Emissive white, and emissive far above white: one bright sample must not decide the pixel.
            for (const f32 emissive : {1.0f, 16.0f})
            {
                EdgeScene off;
                REQUIRE(off.Create(device.Get(), AntiAliasing::Off));
                EdgeScene smooth;
                REQUIRE(smooth.Create(device.Get(), method));
                const Vec4 color(emissive, emissive, emissive, 1.0f);
                off.frame.Materials()->SetVec4(off.material, "emissive_color", color);
                smooth.frame.Materials()->SetVec4(smooth.material, "emissive_color", color);
                const Vector<u8> plain = off.Draw();
                const Vector<u8> edges = smooth.Draw();
                CHECK(Between(plain, Highest(plain)) == 0);
                CHECK(Between(edges, Highest(plain)) > 20);
                CHECK(FlatDifferences(plain, edges) == 0);
            }
            // Lit by a sun and point lights, each sample by itself.
            EdgeScene off;
            REQUIRE(off.Create(device.Get(), AntiAliasing::Off));
            EdgeScene smooth;
            REQUIRE(smooth.Create(device.Get(), method));
            for (EdgeScene* scene : {&off, &smooth})
            {
                scene->frame.Materials()->SetVec4(scene->material, "emissive_color", Vec4(0.0f, 0.0f, 0.0f, 1.0f));
                Light sun;
                sun.direction = Vec3(0.268f, 0.358f, 0.894f);  // unit length
                scene->scene.AddLight(sun);
                for (u32 i = 0; i < 3; ++i)
                {
                    Light point;
                    point.type = LightType::Point;
                    point.position = Vec3(static_cast<f32>(i) - 1.0f, 0.5f, 1.2f);
                    point.radius = 3.0f;
                    scene->scene.AddLight(point);
                }
            }
            const Vector<u8> plain = off.Draw();
            const Vector<u8> edges = smooth.Draw();
            CHECK(Between(edges, Highest(plain)) > Between(plain, Highest(plain)));
            CHECK(FlatDifferences(plain, edges) == 0);
        }
    }
}

TEST_CASE("Multisampling smooths the edge between the sky and a surface", "[rhi][gpu][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if ((device->Caps().sample_counts & 4) == 0)
        {
            continue;
        }
        EdgeScene smooth;
        REQUIRE(smooth.Create(device.Get(), AntiAliasing::Msaa4x));
        smooth.frame.Materials()->SetVec4(smooth.material, "emissive_color", Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        SkySettings sky;
        sky.mode = SkyMode::Procedural;
        sky.zenith = sky.horizon = sky.ground = Vec3(1.0f, 0.0f, 0.0f);
        sky.sun_color = Vec3(0.0f, 0.0f, 0.0f);
        sky.ambient_intensity = 0.0f;
        smooth.frame.SetSky(sky);
        const Vector<u8> edges = smooth.Draw();
        CHECK(Highest(edges) > 100);
        CHECK(Between(edges, Highest(edges)) > 20);
    }
}

TEST_CASE("Every method and render scale can be switched to and survives a reset", "[rhi][gpu][antialiasing]")
{
    u32 ran = 0;
    FOR_EACH_GPU_BACKEND(backend)
    {
        // A machine may lack one of the backends (a hosted Windows runner has no Vulkan driver). Probed before the
        // validation counter starts, which would count the loader's own complaint.
        rhi::DeviceCreateInfo info;
        info.backend = backend;
        info.validation = rhi::ValidationSetting::On;
        info.pipeline_cache = false;
        if (rhi::CreateDevice(info) == nullptr)
        {
            if (gpu_test::GpuRequired())
            {
                FAIL("ENGINE_RHI_REQUIRE_GPU=1 but no " << gpu_test::BackendTag(backend) << " device");
            }
            continue;
        }
        ++ran;
        gpu_test::BackendValidation validation(backend);
        DeviceResources observed;
        rhi::DeviceHost host;
        host.AddObserver(&observed, 0);
        REQUIRE(host.Create(info, rhi::SwapchainDesc{}));
        rhi::Device* device = host.GetDevice();
        {
            EdgeScene scene;
            REQUIRE(scene.Create(device, AntiAliasing::Off, &host, &info, &observed));
            const AntiAliasing methods[] = {AntiAliasing::Off,    AntiAliasing::Smaa,   AntiAliasing::Taa,
                                            AntiAliasing::Msaa2x, AntiAliasing::Msaa4x, AntiAliasing::Msaa8x};
            const auto cycle = [&]
            {
                for (const f32 scale : {0.5f, 1.0f, 2.0f})
                {
                    for (const AntiAliasing method : methods)
                    {
                        RenderSettings settings = scene.frame.GetRenderer()->Settings();
                        settings.SetEnum(settings::kAntiAliasing, static_cast<u32>(method));
                        settings.SetFloat(settings::kRenderScale, scale);
                        REQUIRE(scene.frame.GetRenderer()->ApplySettings(settings).ok);
                        CHECK(Highest(scene.Draw()) > 200);
                    }
                }
            };
            cycle();
            const rhi::ResourceCounts before = device->Resources();
            cycle();
            CHECK(device->Resources().textures == before.textures);
            CHECK(device->Resources().pipelines == before.pipelines);
            observed.OnDeviceReleasing(0);
            REQUIRE(observed.OnDeviceCreated(device, 1));
            cycle();
            CHECK(device->Resources().textures == before.textures);
            CHECK(device->Resources().pipelines == before.pipelines);
        }
        host.Destroy();
    }
    if (ran == 0)
    {
        SKIP("no GPU device on this machine");
    }
}
