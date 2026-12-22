#include "containers/vector.h"

#include <catch2/catch_test_macros.hpp>

#include "renderer/antialiasing.h"
#include "renderer/device_resources.h"
#include "renderer/render_scene.h"
#include "renderer/scene_frame.h"
#include "rhi/device_host.h"
#include "rhi/null/null_device.h"
#include "rhi/rhi.h"

using namespace vse;
using namespace vse::renderer;

TEST_CASE("The temporal jitter repeats every 8 frames around the pixel's centre", "[renderer][antialiasing]")
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    for (u32 i = 0; i < 8; ++i)
    {
        const Vec2 offset = TemporalJitter(i);
        CHECK(offset.x >= -0.5f);
        CHECK(offset.x <= 0.5f);
        CHECK(offset.y >= -0.5f);
        CHECK(offset.y <= 0.5f);
        CHECK(TemporalJitter(i + 8).x == offset.x);
        CHECK(TemporalJitter(i + 8).y == offset.y);
        x += offset.x;
        y += offset.y;
    }
    CHECK(x / 8.0f > -0.07f);
    CHECK(x / 8.0f < 0.07f);
    CHECK(y / 8.0f > -0.07f);
    CHECK(y / 8.0f < 0.07f);
}

TEST_CASE("The scaled size is rounded and stays between 1 and the device's limit", "[renderer][antialiasing]")
{
    CHECK(ScaledExtent(1920, 0.25f, 16384) == 480);
    CHECK(ScaledExtent(1, 0.25f, 16384) == 1);
    CHECK(ScaledExtent(1280, 2.0f, 16384) == 2560);
    CHECK(ScaledExtent(1280, 2.0f, 2000) == 2000);
    CHECK(ScaledExtent(3, 0.5f, 16384) == 2);
}

TEST_CASE("Multisampling methods have their sample counts, and no method runs before it exists",
          "[renderer][antialiasing]")
{
    CHECK(SamplesOf(AntiAliasing::Off) == 1);
    CHECK(SamplesOf(AntiAliasing::Smaa) == 1);
    CHECK(SamplesOf(AntiAliasing::Taa) == 1);
    CHECK(SamplesOf(AntiAliasing::Msaa2x) == 2);
    CHECK(SamplesOf(AntiAliasing::Msaa4x) == 4);
    CHECK(SamplesOf(AntiAliasing::Msaa8x) == 8);
    const rhi::DeviceCaps caps;
    CHECK(ResolveAntiAliasing(AntiAliasing::Off, caps) == AntiAliasing::Off);
    CHECK(ResolveAntiAliasing(AntiAliasing::Smaa, caps) == AntiAliasing::Smaa);
    rhi::DeviceCaps metal = caps;  // every shader format has the filters' shaders
    metal.shader_format = rhi::ShaderFormat::MetalLib;
    metal.max_color_attachments = 8;  // the temporal filter needs five
    CHECK(ResolveAntiAliasing(AntiAliasing::Smaa, metal) == AntiAliasing::Smaa);
    CHECK(ResolveAntiAliasing(AntiAliasing::Taa, metal) == AntiAliasing::Taa);
    // A device without multisampling takes the filter; one with fewer samples takes the next lower count.
    CHECK(ResolveAntiAliasing(AntiAliasing::Msaa8x, caps) == AntiAliasing::Smaa);
    rhi::DeviceCaps four = caps;
    four.sample_counts = 1 | 4;
    CHECK(ResolveAntiAliasing(AntiAliasing::Msaa8x, four) == AntiAliasing::Msaa4x);
    CHECK(ResolveAntiAliasing(AntiAliasing::Msaa4x, four) == AntiAliasing::Msaa4x);
    CHECK(ResolveAntiAliasing(AntiAliasing::Msaa2x, four) == AntiAliasing::Smaa);
    metal.sample_counts = 1 | 2 | 4;
    CHECK(ResolveAntiAliasing(AntiAliasing::Msaa4x, metal) == AntiAliasing::Msaa4x);
}

namespace
{

struct SizeHook
{
    u32 width = 0;
    u32 height = 0;
};

void NoteSize(const FrameContext& context, void* user, const GBufferTargets&, GraphResource accum)
{
    SizeHook* hook = static_cast<SizeHook*>(user);
    const rhi::TextureDesc& desc = context.graph->TextureDescOf(accum);
    hook->width = desc.width;
    hook->height = desc.height;
}

}  // namespace

TEST_CASE("The scene is drawn at the render scale and the frame keeps no objects for it", "[renderer][antialiasing]")
{
    const f32 scales[] = {0.5f, 1.0f, 2.0f};
    for (const f32 scale : scales)
    {
        rhi::NullDevicePtr device = rhi::CreateNullDevice(rhi::NullDeviceOptions{});
        {
            RenderSettings settings;
            settings.SetFloat(settings::kRenderScale, scale);
            SceneFrame frame;
            SceneFrameSetup setup;
            setup.device = device.Get();
            setup.max_objects = 16;
            setup.max_lights = 4;
            setup.initial_settings = &settings;
            REQUIRE(frame.Create(setup));
            SizeHook hook;
            SceneFrameCompose compose;
            compose.after_lighting = &NoteSize;
            compose.user = &hook;
            frame.SetCompose(compose);
            RenderScene scene(RenderSceneDesc{});
            Camera camera = MakeLookAtCamera(Vec3(0, 0, 3), Vec3(0, 0, 0), Vec3(0, 1, 0));
            rhi::TextureDesc td;
            td.width = 64;
            td.height = 48;
            td.format = rhi::Format::RGBA8_SRGB;
            td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
            const rhi::TextureHandle target = device->CreateTexture(td);
            FrameTarget ft;
            ft.texture = target;
            ft.width = 64;
            ft.height = 48;
            ft.format = rhi::Format::RGBA8_SRGB;
            ft.initial = rhi::ResourceState::Undefined;
            ft.final_state = rhi::ResourceState::CopySrc;
            for (int i = 0; i < 3; ++i)
            {
                REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
            }
            CHECK(hook.width == static_cast<u32>(64.0f * scale));
            CHECK(hook.height == static_cast<u32>(48.0f * scale));
            const rhi::ResourceCounts before = device->Resources();
            for (int i = 0; i < 3; ++i)
            {
                REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
            }
            CHECK(device->Resources().textures == before.textures);
            CHECK(device->Resources().pipelines == before.pipelines);
            CHECK(device->ErrorCount() == 0);
            device->DestroyTexture(target);
        }
    }
}

TEST_CASE("The scale pass survives a reset and a change of scale with the same device objects",
          "[renderer][antialiasing]")
{
    rhi::NullDevicePtr device = rhi::CreateNullDevice(rhi::NullDeviceOptions{});
    DeviceResources resources;
    {
        RenderSettings settings;
        settings.SetFloat(settings::kRenderScale, 0.5f);
        SceneFrame frame;
        SceneFrameSetup setup;
        setup.device = device.Get();
        setup.resources = &resources;
        setup.max_objects = 16;
        setup.max_lights = 4;
        setup.initial_settings = &settings;
        REQUIRE(frame.Create(setup));
        SizeHook hook;
        SceneFrameCompose compose;
        compose.after_lighting = &NoteSize;
        compose.user = &hook;
        frame.SetCompose(compose);
        RenderScene scene(RenderSceneDesc{});
        const Camera camera = MakeLookAtCamera(Vec3(0, 0, 3), Vec3(0, 0, 0), Vec3(0, 1, 0));
        rhi::TextureDesc td;
        td.width = 64;
        td.height = 48;
        td.format = rhi::Format::RGBA8_SRGB;
        td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        const rhi::TextureHandle target = device->CreateTexture(td);
        FrameTarget ft;
        ft.texture = target;
        ft.width = 64;
        ft.height = 48;
        ft.format = rhi::Format::RGBA8_SRGB;
        ft.initial = rhi::ResourceState::Undefined;
        ft.final_state = rhi::ResourceState::CopySrc;
        REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
        const rhi::ResourceCounts before = device->Resources();
        resources.OnDeviceReleasing(0);
        REQUIRE(resources.OnDeviceCreated(device.Get(), 1));
        REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
        CHECK(device->Resources().shaders == before.shaders);
        CHECK(device->Resources().pipelines == before.pipelines);
        CHECK(hook.width == 32);
        RenderSettings changed = frame.GetRenderer()->Settings();
        changed.SetFloat(settings::kRenderScale, 2.0f);
        REQUIRE(frame.GetRenderer()->ApplySettings(changed).ok);
        REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
        CHECK(hook.width == 128);
        CHECK(device->ErrorCount() == 0);
        device->DestroyTexture(target);
    }
}

TEST_CASE("Switching smaa on and off and resetting the device leaves the same device objects",
          "[renderer][antialiasing]")
{
    DeviceResources resources;
    rhi::DeviceHost host;
    host.AddObserver(&resources, 0);
    rhi::DeviceCreateInfo info;
    info.backend = rhi::Backend::Null;
    REQUIRE(host.Create(info, rhi::SwapchainDesc{}));
    rhi::Device* device = host.GetDevice();
    {
        RenderSettings initial;
        initial.SetEnum(settings::kBackend, 0);
        SceneFrame frame;
        SceneFrameSetup setup;
        setup.device = device;
        setup.resources = &resources;
        setup.host = &host;
        setup.create_info = info;
        setup.initial_settings = &initial;
        setup.max_objects = 16;
        setup.max_lights = 4;
        REQUIRE(frame.Create(setup));
        RenderScene scene(RenderSceneDesc{});
        const Camera camera = MakeLookAtCamera(Vec3(0, 0, 3), Vec3(0, 0, 0), Vec3(0, 1, 0));
        rhi::TextureDesc td;
        td.width = 64;
        td.height = 48;
        td.format = rhi::Format::RGBA8_SRGB;
        td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        const rhi::TextureHandle target = device->CreateTexture(td);
        FrameTarget ft;
        ft.texture = target;
        ft.width = 64;
        ft.height = 48;
        ft.format = rhi::Format::RGBA8_SRGB;
        ft.initial = rhi::ResourceState::Undefined;
        ft.final_state = rhi::ResourceState::CopySrc;
        const auto render = [&](AntiAliasing method)
        {
            RenderSettings settings = frame.GetRenderer()->Settings();
            settings.SetEnum(settings::kAntiAliasing, static_cast<u32>(method));
            REQUIRE(frame.GetRenderer()->ApplySettings(settings).ok);
            REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
        };
        render(AntiAliasing::Smaa);
        const rhi::ResourceCounts before = device->Resources();
        for (int i = 0; i < 10; ++i)
        {
            render(AntiAliasing::Off);
            render(AntiAliasing::Smaa);
        }
        CHECK(device->Resources().textures == before.textures);
        CHECK(device->Resources().pipelines == before.pipelines);
        resources.OnDeviceReleasing(0);
        REQUIRE(resources.OnDeviceCreated(device, 1));
        render(AntiAliasing::Smaa);
        CHECK(device->Resources().shaders == before.shaders);
        CHECK(device->Resources().pipelines == before.pipelines);
        CHECK(device->Resources().samplers == before.samplers);
        CHECK(static_cast<rhi::NullDevice*>(device)->ErrorCount() == 0);
        device->DestroyTexture(target);
    }
    host.Destroy();
}
