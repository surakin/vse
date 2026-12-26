// The scene frame's shadows on the null device: the casters' room, which sun has the map, and what turns shadows off.
#include <catch2/catch_test_macros.hpp>

#include "lang/initializer_list.h"
#include "renderer/device_resources.h"
#include "renderer/mesh.h"
#include "renderer/scene_frame.h"
#include "renderer/shadow_atlas_map.h"
#include "rhi/device_host.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::renderer;

namespace
{

// A cube in the picture and one behind the camera, on a null device.
struct ShadowStage
{
    DeviceResources resources;
    rhi::DeviceHost host;
    rhi::NullDevicePtr plain;  // without a host
    rhi::Device* device = nullptr;
    SceneFrame frame;
    GpuMesh cube;
    RenderScene scene;
    Camera camera = MakeLookAtCamera(Vec3(0, 1, 4), Vec3(0, 0, 0), Vec3(0, 1, 0));
    rhi::TextureHandle target;

    u32 buffer_lights;  // the light buffer's room

    explicit ShadowStage(u32 max_lights = 64, u32 in_buffer = 4)
        : scene(RenderSceneDesc{.max_lights = max_lights}), buffer_lights(in_buffer)
    {
    }

    void Create(ShadowQuality quality, const rhi::NullDeviceOptions* options = nullptr, int gbuffer_layer = -1)
    {
        RenderSettings settings;
        settings.SetEnum(settings::kBackend, 0);
        settings.SetEnum(settings::kShadows, static_cast<u32>(quality));
        settings.SetEnum(settings::kAntiAliasing, static_cast<u32>(AntiAliasing::Off));
        SceneFrameSetup setup;
        if (options != nullptr)
        {
            plain = rhi::CreateNullDevice(*options);
            device = plain.Get();
        }
        else
        {
            host.AddObserver(&resources, 0);
            setup.create_info.backend = rhi::Backend::Null;
            REQUIRE(host.Create(setup.create_info, rhi::SwapchainDesc{}));
            device = host.GetDevice();
            setup.host = &host;
        }
        setup.device = device;
        setup.resources = &resources;
        setup.max_objects = 8;
        setup.max_lights = buffer_lights;
        setup.gbuffer_layer = gbuffer_layer;
        setup.initial_settings = &settings;
        REQUIRE(frame.Create(setup));
        MeshData data;
        REQUIRE(MakeCubeMesh(1.0f, &data) == nullptr);
        REQUIRE(cube.Create(device, data, "cube"));
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        cube.RecordPrepare(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        device->Submit(lists, 1);
        device->EndFrame();
        cube.MarkReady();
        const MaterialId material = CreateGBufferMaterial(frame.Materials(), frame.Templates(), GBufferOptions{},
                                                          "white");
        RenderObjectDesc od;
        od.mesh = &cube;
        od.material = material.index;
        scene.AddObject(od);
        od.transform.col[3] = Vec4(0, 0, 8, 1);
        scene.AddObject(od);
        rhi::TextureDesc td;
        td.width = 64;
        td.height = 64;
        td.format = rhi::Format::RGBA8_SRGB;
        td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        target = device->CreateTexture(td);
    }
    ~ShadowStage()
    {
        frame.Destroy();
        cube.Release();
        device->DestroyTexture(target);
        if (!plain)
        {
            host.Destroy();
        }
    }
    FrameStatus Try()
    {
        FrameTarget ft;
        ft.texture = target;
        ft.width = 64;
        ft.height = 64;
        ft.format = rhi::Format::RGBA8_SRGB;
        ft.initial = rhi::ResourceState::Undefined;
        ft.final_state = rhi::ResourceState::CopySrc;
        return frame.Render(&scene, &camera, &ft);
    }
    const SceneShadowStats& Draw()
    {
        REQUIRE(Try() == FrameStatus::Ok);
        return frame.Shadows();
    }
    void Set(ShadowQuality quality)
    {
        RenderSettings settings = frame.GetRenderer()->Settings();
        settings.SetEnum(settings::kShadows, static_cast<u32>(quality));
        REQUIRE(frame.GetRenderer()->ApplySettings(settings).ok);
    }
    u32 Errors() const { return static_cast<const rhi::NullDevice*>(device)->ErrorCount(); }
};

Light Sun()
{
    Light sun;
    sun.direction = Vec3(0.3f, 1.0f, 0.2f);
    return sun;
}

}  // namespace

TEST_CASE("The scene frame draws the sun's cascades with room for casters out of view", "[renderer][shadows]")
{
    ShadowStage s;
    s.Create(ShadowQuality::Off);
    s.scene.AddLight(Sun());
    CHECK(s.Draw().sun_cascades == 0);
    CHECK(s.frame.Shadows().caster_room == 0);
    const rhi::ResourceCounts off = s.device->Resources();
    const struct
    {
        ShadowQuality quality;
        u32 cascades;
    } rows[] = {{ShadowQuality::Low, 2}, {ShadowQuality::Medium, 3}, {ShadowQuality::High, 4}, {ShadowQuality::Low, 2}};
    for (const auto& row : rows)
    {
        s.Set(row.quality);
        for (int i = 0; i < 4; ++i)
        {
            const SceneShadowStats& on = s.Draw();
            CHECK(on.sun_cascades == row.cascades);
            CHECK(on.caster_room == 8);
            CHECK(on.casters.casters == 2);
            CHECK(on.casters.shared == 1);
            CHECK(on.casters.written == 1);
            CHECK(on.casters.records_dropped == 0);
            CHECK(on.sun.tiles == row.cascades);
            CHECK(on.sun.draws >= 2);
            CHECK(on.sun.refused == 0);
        }
    }
    const rhi::ResourceCounts on = s.device->Resources();
    CHECK(on.buffers == off.buffers);
    CHECK(on.textures > off.textures);
    s.resources.OnDeviceReleasing(0);
    REQUIRE(s.resources.OnDeviceCreated(s.device, 1));
    CHECK(s.Draw().sun_cascades == 2);
    CHECK(s.device->Resources().shaders == on.shaders);
    CHECK(s.device->Resources().samplers == on.samplers);
    CHECK(s.device->Resources().pipelines == on.pipelines);
    s.Set(ShadowQuality::Off);
    CHECK(s.Draw().sun_cascades == 0);
    CHECK(s.frame.Shadows().caster_room == 0);
    CHECK(s.Errors() == 0);
}

TEST_CASE("The picture comes back after shadows asked for room in a full memory", "[renderer][shadows]")
{
    Atomic<u64> limit{256ull << 20};
    rhi::NullDeviceOptions options;
    options.buffer_limit = &limit;
    ShadowStage s;
    s.Create(ShadowQuality::Low, &options);
    s.scene.AddLight(Sun());
    limit.Store(1);  // the first frame asks for the casters' room
    CHECK(s.Try() == FrameStatus::Failed);
    CHECK(s.Try() == FrameStatus::Failed);
    limit.Store(256ull << 20);
    CHECK(s.Draw().sun_cascades == 0);  // the room is not asked for again until the setting or the device changes
    CHECK(s.frame.Shadows().caster_room == 0);
    s.resources.OnDeviceReleasing(0);
    REQUIRE(s.resources.OnDeviceCreated(s.device, 1));
    CHECK(s.Draw().sun_cascades == 0);
    s.frame.Rebind(s.device, nullptr);
    CHECK(s.Draw().sun_cascades == 2);
}

TEST_CASE("The first directional light that casts has the sun's map, and the others are counted", "[renderer][shadows]")
{
    ShadowStage s;
    s.Create(ShadowQuality::Low);
    CHECK(s.Draw().sun_cascades == 0);
    // Lights that give no light or cast no shadow do not take the map.
    Light none = Sun();
    none.casts_shadows = false;
    s.scene.AddLight(none);
    none = Sun();
    none.intensity = 0.0f;
    s.scene.AddLight(none);
    none = Sun();
    none.color = Vec3(0, 0, 0);
    s.scene.AddLight(none);
    none = Sun();
    none.type = LightType::Ambient;
    s.scene.AddLight(none);
    none.type = LightType::Point;
    s.scene.AddLight(none);
    CHECK(s.Draw().sun_cascades == 0);
    CHECK(s.frame.Shadows().suns_without_map == 0);
    const LightId first = s.scene.AddLight(Sun());
    CHECK(s.Draw().sun_cascades == 2);
    CHECK(s.frame.Shadows().suns_without_map == 0);
    s.scene.AddLight(Sun());
    s.scene.AddLight(Sun());
    CHECK(s.Draw().suns_without_map == 2);
    CHECK(s.frame.Shadows().sun_cascades == 2);
    s.scene.RemoveLight(first);
    CHECK(s.Draw().suns_without_map == 1);
    CHECK(s.frame.Shadows().sun_cascades == 2);
    CHECK(s.Errors() == 0);
}

TEST_CASE("A device without shadow shaders and the G-buffer view draw without shadows", "[renderer][shadows]")
{
    {
        ShadowStage s;
        rhi::NullDeviceOptions options;
        options.caps.depth_clamp = false;  // the sun's near side then reaches the casters
        s.Create(ShadowQuality::Low, &options);
        s.scene.AddLight(Sun());
        CHECK(s.Draw().sun_cascades == 2);
        CHECK(s.frame.Shadows().sun.draws >= 2);
        CHECK(s.Errors() == 0);
    }
    {
        ShadowStage s;
        s.Create(ShadowQuality::Low, nullptr, 0);
        s.scene.AddLight(Sun());
        CHECK(s.Draw().sun_cascades == 0);
        CHECK(s.Errors() == 0);
    }
}

TEST_CASE("Spot lights past the frame's shadow views make no other smaller, and the debug layer draws none",
          "[renderer][shadows]")
{
    const auto add = [](ShadowStage& s, u32 count)
    {
        Light light;
        light.type = LightType::Spot;
        light.position = Vec3(0, 2, 2);  // the camera is inside its sphere: it wants the largest tile
        light.radius = 30.0f;
        for (u32 i = 0; i < count; ++i)
        {
            s.scene.AddLight(light);
        }
    };
    ShadowStage s(512, 512);
    s.Create(ShadowQuality::Medium);
    s.scene.AddLight(Sun());
    add(s, 300);
    const SceneShadowStats& stats = s.Draw();
    const u32 room = kMaxShadowViews - stats.sun_cascades;
    CHECK(stats.atlas_lights == room);
    CHECK(stats.atlas_dropped == 300 - room);
    // Only lights that have a tile are counted. 252 tiles of 256 and one of 512 fill the atlas exactly.
    CHECK(stats.atlas_halved == room - 1);
    CHECK(s.Errors() == 0);

    ShadowStage debug;
    debug.Create(ShadowQuality::Medium, nullptr, static_cast<int>(GBufferLayer::Shadows));
    debug.scene.AddLight(Sun());
    add(debug, 3);
    CHECK(debug.Draw().atlas_lights == 0);
}

TEST_CASE("An atlas that finds no room is not asked for again until it is dropped", "[renderer][shadows]")
{
    rhi::NullDevicePtr device = rhi::CreateNullDevice(rhi::NullDeviceOptions{});
    ShadowAtlasMap map(device.Get());
    ShadowPreset preset;
    preset.atlas_size = 1u << 30;  // past any device
    preset.max_tile_size = 256;
    CHECK_FALSE(map.Ensure(preset));
    const u32 errors = device->ErrorCount();
    CHECK(errors > 0);
    CHECK_FALSE(map.Ensure(preset));
    CHECK(device->ErrorCount() == errors);
    map.Drop();
    CHECK_FALSE(map.Ensure(preset));
    CHECK(device->ErrorCount() > errors);
    preset.atlas_size = 2048;
    CHECK(map.Ensure(preset));
}

TEST_CASE("Lights the light buffer leaves out take no tile from those that are drawn", "[renderer][shadows]")
{
    ShadowStage s;
    s.Create(ShadowQuality::Medium);
    // Far lights that are large on screen first, then four near the camera: the buffer holds the nearest four.
    for (u32 i = 0; i < 6; ++i)
    {
        Light light;
        light.type = LightType::Point;
        light.position = Vec3(0, 0, -200.0f - static_cast<f32>(i));
        light.radius = 150.0f;
        s.scene.AddLight(light);
    }
    for (u32 i = 0; i < 4; ++i)
    {
        Light light;
        light.type = LightType::Point;
        light.position = Vec3(static_cast<f32>(i) - 1.5f, 1.0f, 0.0f);
        light.radius = 3.0f;
        s.scene.AddLight(light);
    }
    const SceneShadowStats& stats = s.Draw();
    CHECK(stats.atlas_lights == 4);
    CHECK(stats.atlas_dropped == 0);
    CHECK(s.Errors() == 0);
}
