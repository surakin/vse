// The drawing side of the application, offscreen on a real device: a screenshot, the same after a forced device reset,
// and a run with no device when there is nothing to draw to.
#include <catch2/catch_test_macros.hpp>

#include "app/application.h"
#include "containers/unique_ptr.h"
#include "ecs/world.h"
#include "io/file.h"
#include "io/path.h"
#include "math/matrix.h"
#include "os/os.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_scene.h"
#include "rhi/rhi.h"
#include "temp_dir.h"

using namespace vse;

namespace
{

// A machine with no usable GPU (a hosted runner) skips these tests; ENGINE_RHI_REQUIRE_GPU=1 makes it fail them.
void RequireGraphicsDevice()
{
    rhi::DeviceCreateInfo info;
    info.pipeline_cache = false;
    if (rhi::CreateDevice(info) != nullptr)
    {
        return;
    }
    const char* required = os::GetEnvironment("ENGINE_RHI_REQUIRE_GPU");
    if (required != nullptr && StringView(required) == StringView("1"))
    {
        FAIL("ENGINE_RHI_REQUIRE_GPU=1 but no graphics device could be created");
    }
    SKIP("no graphics device on this machine");
}

struct CubeProgram : app::Application
{
    using app::Application::Application;
    renderer::GpuMeshPtr cube;
    UniquePtr<renderer::RenderScene> scene;
    u32 reset_at = 0;
    u32 resets = 0;
    u32 draws = 0;
    bool had_device = false;
    bool never_draws = false;
    bool no_recovery = false;
    u32 lose_at = 0;
    u32 change_shaders_at = 0;
    u32 material_index = 0;

    bool OnStart() override
    {
        had_device = Gpu().Device() != nullptr;
        if (!had_device)
        {
            return true;
        }
        renderer::MeshData data;
        if (renderer::MakeCubeMesh(1.0f, &data) != nullptr)
        {
            return false;
        }
        cube = MakeShared<renderer::GpuMesh>();
        if (!cube->Create(Gpu().Device(), data, "cube") || !cube->MakeRecreatable(&Gpu().Resources(), data, "cube") ||
            !Gpu().Upload(Span<const renderer::GpuMeshPtr>(&cube, 1)))
        {
            return false;
        }
        renderer::SceneFrame& frame = *Gpu().Scene();
        const renderer::MaterialId material = renderer::CreateGBufferMaterial(frame.Materials(), frame.Templates(),
                                                                              renderer::GBufferOptions(), "red");
        if (!material.IsValid())
        {
            return false;
        }
        frame.Materials()->SetVec4(material, "base_color", Vec4(0.9f, 0.1f, 0.1f, 1.0f));
        frame.Materials()->SetFloat(material, "roughness", 0.6f);
        renderer::RenderSceneDesc desc;
        desc.max_objects = 4;
        desc.max_lights = 4;
        scene = MakeUnique<renderer::RenderScene>(desc);
        renderer::RenderObjectDesc object;
        object.mesh = cube.Get();
        object.material = material.index;
        material_index = material.index;
        object.transform = Mat4::Identity();
        renderer::Light sun;
        sun.direction = Vec3(0.3f, 0.8f, 0.5f);
        sun.intensity = 3.0f;
        return scene->AddObject(object).IsValid() && scene->AddLight(sun).IsValid();
    }
    void OnSceneSetup(renderer::SceneFrameSetup& setup) override
    {
        if (no_recovery)
        {
            setup.recovery.max_attempts = 0;
        }
    }
    void OnTick(const loop::TickInfo& tick, const app::Input&) override
    {
        if (lose_at != 0 && tick.index + 1 == lose_at)
        {
            Gpu().Device()->InjectDeviceLoss();
        }
        if (change_shaders_at != 0 && tick.index + 1 == change_shaders_at)
        {
            renderer::Renderer& renderer = *Gpu().Scene()->GetRenderer();
            renderer::RenderSettings wanted = renderer.Settings();
            wanted.SetEnum(renderer::settings::kShaderQuality, 0);
            changed = renderer.ApplySettings(wanted).ok;
        }
        if (reset_at != 0 && tick.index + 1 == reset_at)
        {
            Gpu().Scene()->GetRenderer()->ForceDeviceReset();
        }
    }
    void OnDeviceReset(rhi::Device*) override { ++resets; }
    bool changed = false;
    void OnRender(f32) override
    {
        if (never_draws)
        {
            return;
        }
        renderer::Camera camera;
        camera.position = Vec3(0.0f, 0.0f, 3.0f);
        camera.aspect = Gpu().AspectRatio();
        if (Draw(*scene, camera) == renderer::FrameStatus::Ok)
        {
            ++draws;
        }
    }
};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "app_test";
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = 64;
    desc.screenshot_height = 48;
    return desc;
}

i32 RunWith(app::Application& application, const char* first, const char* second = nullptr, const char* third = nullptr)
{
    Vector<char*> argv;
    argv.Push(const_cast<char*>("app_test"));
    for (const char* a : {first, second, third})
    {
        if (a != nullptr)
        {
            argv.Push(const_cast<char*>(a));
        }
    }
    return application.Main(static_cast<int>(argv.Size()), argv.Data());
}

Vector<byte> Read(const io::Path& path)
{
    Vector<byte> bytes;
    REQUIRE(io::ReadFile(path, &bytes).Ok());
    return bytes;
}

}  // namespace

TEST_CASE("Application: a screenshot is drawn offscreen, the same again after a device reset", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    const io::Path first = dir.Path().Join("first.ppm");
    const io::Path second = dir.Path().Join("second.ppm");
    String<HeapAllocator> first_arg(HeapAllocator::Default(), StringView("--screenshot="));
    first_arg.Append(first.View());
    String<HeapAllocator> second_arg(HeapAllocator::Default(), StringView("--screenshot="));
    second_arg.Append(second.View());

    {
        CubeProgram program(Desc());
        REQUIRE(RunWith(program, first_arg.CStr(), "--frames=8", "--set=renderer.antialiasing=off") == 0);
        CHECK(program.had_device);
        CHECK(program.draws > 0);
        CHECK(program.resets == 0);
    }
    const Vector<byte> picture = Read(first);
    const usize header = sizeof("P6\n64 48\n255\n") - 1;
    REQUIRE(picture.Size() == header + 64 * 48 * 3);
    // The cube in the middle is red; the corner is not.
    const auto pixel = [&](u32 x, u32 y) { return header + (static_cast<usize>(y) * 64 + x) * 3; };
    CHECK(picture[pixel(32, 24)] > 60);
    CHECK(picture[pixel(32, 24)] > picture[pixel(32, 24) + 1] + 30);
    CHECK(picture[pixel(1, 1)] < picture[pixel(32, 24)]);

    CubeProgram again(Desc());
    again.reset_at = 4;
    REQUIRE(RunWith(again, second_arg.CStr(), "--frames=8", "--set=renderer.antialiasing=off") == 0);
    CHECK(again.resets == 1);
    const Vector<byte> after = Read(second);
    REQUIRE(after.Size() == picture.Size());
    usize differing = 0;
    for (usize i = 0; i < picture.Size(); ++i)
    {
        differing += picture[i] != after[i] ? 1 : 0;
    }
    CHECK(differing == 0);
}

TEST_CASE("Application: a headless run makes no device", "[app]")
{
    CubeProgram program(Desc());
    CHECK(RunWith(program, "--headless", "--frames=3") == 0);
    CHECK(!program.had_device);
    CHECK(program.draws == 0);
}

namespace
{

// A program that records its own frames: it clears the screenshot texture, and makes the device again when asked.
struct ClearProgram : app::Application
{
    using app::Application::Application;
    u32 recover_at = 0;
    u32 resets = 0;
    bool recovered = false;
    f32 red = 0.0f;

    void OnTick(const loop::TickInfo& tick, const app::Input&) override
    {
        if (recover_at != 0 && tick.index + 1 == recover_at)
        {
            Gpu().Device()->InjectDeviceLoss();
            recovered = Gpu().Recover();
        }
    }
    void OnDeviceReset(rhi::Device*) override { ++resets; }
    void OnRender(f32) override
    {
        rhi::Device& device = *Gpu().Device();
        device.BeginFrame();
        rhi::CommandList* list = device.CreateCommandList();
        list->Begin();
        list->Barrier(Gpu().Target(), rhi::ResourceState::Undefined, rhi::ResourceState::ColorAttachment);
        rhi::RenderingDesc pass;
        pass.color[0].texture = Gpu().Target();
        pass.color[0].clear_color[0] = red;
        pass.color[0].clear_color[1] = 1.0f;
        pass.color_count = 1;
        list->BeginRendering(pass);
        list->EndRendering();
        list->Barrier(Gpu().Target(), rhi::ResourceState::ColorAttachment, rhi::ResourceState::CopySrc);
        list->End();
        rhi::CommandList* lists[] = {list};
        device.Submit(lists, 1);
        device.EndFrame();
        Gpu().TargetDrawn();
    }
};

}  // namespace

TEST_CASE("Application: a settings change that keeps the device is not a device reset", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(dir.Path().Join("a.ppm").View());
    CubeProgram program(Desc());
    program.change_shaders_at = 3;
    CHECK(RunWith(program, arg.CStr(), "--frames=6") == 0);
    CHECK(program.changed);
    CHECK(program.resets == 0);
}

TEST_CASE("Application: a lost device with no recovery ends the run", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(dir.Path().Join("a.ppm").View());
    CubeProgram program(Desc());
    program.no_recovery = true;
    program.lose_at = 3;
    CHECK(RunWith(program, arg.CStr(), "--frames=50") == app::Application::kExitDeviceLost);
    CHECK(program.draws < 10);
}

TEST_CASE("Application: a screenshot of nothing fails", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    const io::Path file = dir.Path().Join("a.ppm");
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(file.View());
    CubeProgram program(Desc());
    program.never_draws = true;
    CHECK(RunWith(program, arg.CStr(), "--frames=3") == app::Application::kExitFailure);
    Vector<byte> bytes;
    CHECK(!io::ReadFile(file, &bytes).Ok());
}

TEST_CASE("Application: a device-level program draws its own frames and makes a lost device again", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    const io::Path file = dir.Path().Join("a.ppm");
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(file.View());
    app::ApplicationDesc desc = Desc();
    desc.drawing = app::DrawingLevel::Device;
    ClearProgram program(desc);
    program.recover_at = 3;
    REQUIRE(RunWith(program, arg.CStr(), "--frames=6") == 0);
    CHECK(program.recovered);
    CHECK(program.resets == 1);
    const Vector<byte> picture = Read(file);
    CHECK(picture[picture.Size() - 3] == 0);
    CHECK(picture[picture.Size() - 2] == 255);
}

namespace
{

// A program with its own frame count, scheduler size and verdict on the picture.
struct VerdictProgram : ClearProgram
{
    using ClearProgram::ClearProgram;
    bool accept = true;
    bool fail_at_shutdown = false;
    u64 ticks = 0;
    u32 threads = 0;
    u32 seen_width = 0;
    byte green = static_cast<byte>(0);

    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override
    {
        SetFrames(5);
        return ClearProgram::OnCommandLine(line);
    }
    jobs::Scheduler::Config OnSchedulerConfig() override
    {
        jobs::Scheduler::Config config;
        config.participants = 3;
        return config;
    }
    bool OnStart() override
    {
        threads = static_cast<u32>(Jobs().ParticipantCount());
        return true;
    }
    void OnTick(const loop::TickInfo&, const app::Input&) override { ++ticks; }
    bool OnScreenshot(Span<const byte> rgba, u32 width, u32) override
    {
        seen_width = width;
        green = rgba[1];
        return accept;
    }
    void OnShutdown() override
    {
        if (fail_at_shutdown)
        {
            Fail(7);
        }
    }
};

}  // namespace

TEST_CASE("Application: a program's own frame count, threads and verdict on the run", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(dir.Path().Join("a.ppm").View());
    app::ApplicationDesc desc = Desc();
    desc.drawing = app::DrawingLevel::Device;
    {
        VerdictProgram program(desc);
        CHECK(RunWith(program, arg.CStr()) == 0);
        CHECK(program.ticks == 5);
        CHECK(program.threads == 3);
        CHECK(program.seen_width == 64);
        CHECK(program.green == static_cast<byte>(255));
    }
    {
        VerdictProgram program(desc);
        program.accept = false;
        CHECK(RunWith(program, arg.CStr()) == app::Application::kExitFailure);
    }
    {
        VerdictProgram program(desc);
        program.fail_at_shutdown = true;
        CHECK(RunWith(program, arg.CStr()) == 7);
    }
}

namespace
{

struct ResizingProgram : ClearProgram
{
    using ClearProgram::ClearProgram;
    bool OnStart() override { return Gpu().ResizeTarget(32, 16); }
};

}  // namespace

TEST_CASE("Application: the screenshot texture has the format the program asks for", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    const io::Path file = dir.Path().Join("a.ppm");
    arg.Append(file.View());
    app::ApplicationDesc desc = Desc();
    desc.drawing = app::DrawingLevel::Device;
    desc.screenshot_format = rhi::Format::RGBA8_UNorm;
    ResizingProgram program(desc);
    program.red = 0.5f;
    REQUIRE(RunWith(program, arg.CStr()) == 0);
    const Vector<byte> picture = Read(file);
    CHECK(picture.Size() == StringView("P6\n32 16\n255\n").Length() + 32 * 16 * 3);
    const u32 red = static_cast<u32>(picture[picture.Size() - 3]);
    CHECK(red >= 127);  // an sRGB texture would hold about 188
    CHECK(red <= 128);
}

namespace
{

struct Counter
{
    u32 ticks = 0;
};

// An editor in small: the edit world stands still, a play world beside it advances with the simulation and can be
// paused and stepped, and each world has a view of its own.
struct EditorProgram : CubeProgram
{
    using CubeProgram::CubeProgram;
    static constexpr u32 kViewWidth = 64;
    static constexpr u32 kViewHeight = 48;

    ecs::World edit;
    ecs::World play;
    ecs::Entity edit_entity;
    ecs::Entity play_entity;
    UniquePtr<renderer::RenderScene> edit_scene;
    rhi::TextureHandle edit_view;
    Vector<u32> ticks_of_frame;
    u32 ticks_this_frame = 0;
    u32 frame = 0;
    Vector<byte> edit_picture;

    bool OnStart() override
    {
        if (!CubeProgram::OnStart())
        {
            return false;
        }
        edit_entity = edit.Create(Counter{});
        play_entity = play.Create(Counter{});
        renderer::RenderSceneDesc desc;
        desc.max_objects = 4;
        desc.max_lights = 4;
        edit_scene = MakeUnique<renderer::RenderScene>(desc);
        renderer::RenderObjectDesc object;
        object.mesh = cube.Get();
        object.material = material_index;
        object.transform = Mat4::Identity();
        renderer::Light sun;
        sun.direction = Vec3(0.3f, 0.8f, 0.5f);
        sun.intensity = 3.0f;
        rhi::TextureDesc texture;
        texture.width = kViewWidth;
        texture.height = kViewHeight;
        texture.format = rhi::Format::RGBA8_SRGB;
        texture.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        edit_view = Gpu().Device()->CreateTexture(texture);
        return edit_view.IsValid() && edit_scene->AddObject(object).IsValid() && edit_scene->AddLight(sun).IsValid();
    }
    // The editor's keys: pause at frame 4, one step at frame 6, play again at frame 9, leave at frame 12.
    void OnInput(const app::Input&) override
    {
        ++frame;
        if (frame == 4)
        {
            SetPaused(true);
        }
        else if (frame == 6)
        {
            StepOnce();
        }
        else if (frame == 9)
        {
            SetPaused(false);
        }
        else if (frame == 12)
        {
            Quit(0);
        }
    }
    void OnTick(const loop::TickInfo&, const app::Input&) override
    {
        ++play.Get<Counter>(play_entity)->ticks;
        ++ticks_this_frame;
    }
    void OnFrame(f64) override
    {
        ticks_of_frame.Push(ticks_this_frame);
        ticks_this_frame = 0;
    }
    void OnRender(f32) override
    {
        renderer::Camera camera;
        camera.position = Vec3(0.0f, 0.0f, 3.0f);
        camera.aspect = Gpu().AspectRatio();
        if (Draw(*scene, camera) == renderer::FrameStatus::Ok)
        {
            ++draws;
        }
        camera.position = Vec3(0.0f, 0.0f, 6.0f);  // the second view looks from further away
        renderer::FrameTarget target;
        target.texture = edit_view;
        target.width = kViewWidth;
        target.height = kViewHeight;
        target.format = rhi::Format::RGBA8_SRGB;
        target.initial = rhi::ResourceState::Undefined;
        target.final_state = rhi::ResourceState::CopySrc;
        if (Gpu().Scene()->Render(edit_scene.Get(), &camera, &target) != renderer::FrameStatus::Ok)
        {
            Quit(kExitFailure);
        }
    }
    void OnShutdown() override
    {
        edit_picture.Resize(static_cast<usize>(kViewWidth) * kViewHeight * 4);
        Gpu().WaitIdle();
        if (!Gpu().Device()->ReadbackTexture(edit_view, 0, 0, edit_picture.Data(), edit_picture.Size(),
                                             rhi::ResourceState::CopySrc))
        {
            Fail();
        }
        Gpu().Device()->DestroyTexture(edit_view);
    }
};

// The red pixels of `count` pixels of `step` bytes each, from `data`.
u32 RedPixels(const byte* data, usize count, usize step)
{
    u32 red = 0;
    for (usize i = 0; i < count; ++i)
    {
        const byte* p = data + i * step;
        red += static_cast<u32>(p[0]) > static_cast<u32>(p[1]) + 50 ? 1u : 0u;
    }
    return red;
}

}  // namespace

TEST_CASE("Application: pause, single step, two worlds and two views", "[app][gpu]")
{
    RequireGraphicsDevice();
    io_test::TempDir dir;
    const io::Path file = dir.Path().Join("a.ppm");
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(file.View());
    EditorProgram program(Desc());
    REQUIRE(RunWith(program, arg.CStr(), "--frames=1000") == 0);

    // Frame 1 has no time behind it, nor has the frame that resumes; the pause holds the ticks but for the one step.
    const u32 expected[] = {0, 1, 1, 0, 0, 1, 0, 0, 0, 1, 1};
    REQUIRE(program.ticks_of_frame.Size() == 11);
    for (usize i = 0; i < 11; ++i)
    {
        CHECK(program.ticks_of_frame[i] == expected[i]);
    }
    CHECK(program.play.Get<Counter>(program.play_entity)->ticks == 5);
    CHECK(program.edit.Get<Counter>(program.edit_entity)->ticks == 0);

    const Vector<byte> picture = Read(file);
    const usize pixels = 64 * 48;
    const u32 near_red = RedPixels(picture.Data() + picture.Size() - pixels * 3, pixels, 3);
    const u32 far_red = RedPixels(program.edit_picture.Data(), pixels, 4);
    CHECK(far_red > 0);
    CHECK(near_red > 2 * far_red);
}
