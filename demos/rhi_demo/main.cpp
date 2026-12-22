// rhi_demo: opens a window, creates a device (Vulkan or Direct3D 12: the `renderer.backend` setting) and swapchain, and
// draws a textured, depth-tested cube lit by a light that orbits it. Arrow keys or dragging with the left mouse button
// orbit the camera, the wheel zooms. Closes when the window does; logs the average frame time once a second. See
// README.md for the options.

#include "app/application.h"
#include "containers/unique_ptr.h"
#include "cstr/cstr.h"
#include "cstr/format.h"
#include "cstr/number.h"
#include "cube_scene.h"
#include "io/file.h"
#include "io/file_system.h"
#include "lang/scalar.h"
#include "os/console.h"
#include "debug/program_setup.h"
#include "log/output.h"
#include "os/os.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "rhi/backend_registry.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "rhi/uniform_ring.h"
#include "textures.h"
#include "build_paths.h"

using namespace vse;
using namespace vse::rhi;

namespace
{

// If memory grows by more than this between frame 100 and the last frame of a run of at least kMemoryCheckFrames
// frames, the run fails: it points at a per-frame leak.
constexpr long kMemoryCheckStart = 100;
constexpr long kMemoryCheckFrames = 200;
constexpr long kMemoryGrowthLimitKiB = 8 * 1024;

constexpr u32 kShotSize = 256;

// The clear color at time `t`: three out-of-phase sine waves, darkened so the cube stands out.
void BackgroundAt(double t, f32 out[4])
{
    out[0] = static_cast<f32>(0.5 + 0.5 * Sin(t * 1.0)) * 0.3f;
    out[1] = static_cast<f32>(0.5 + 0.5 * Sin(t * 1.3 + 2.0)) * 0.3f;
    out[2] = static_cast<f32>(0.5 + 0.5 * Sin(t * 0.7 + 4.0)) * 0.3f;
    out[3] = 1.0f;
}

// An orbit camera around the origin.
struct OrbitCamera
{
    f32 yaw = 0.6f;
    f32 pitch = 0.35f;
    f32 distance = 3.2f;

    void Rotate(f32 dyaw, f32 dpitch)
    {
        yaw += dyaw;
        pitch += dpitch;
        pitch = pitch < -1.4f ? -1.4f : (pitch > 1.4f ? 1.4f : pitch);  // stay off the poles
    }
    void Zoom(f32 delta)
    {
        distance += delta;
        distance = distance < 1.6f ? 1.6f : (distance > 8.0f ? 8.0f : distance);
    }
    Mat4 View() const
    {
        const Vec3 eye(distance * Cos(pitch) * Sin(yaw), distance * Sin(pitch), distance * Cos(pitch) * Cos(yaw));
        return demo::LookAt(eye, Vec3(0, 0, 0), Vec3(0, 1, 0));
    }
};

// The light circles the cube once every 8 seconds, above the equator.
demo::Lighting LightAt(double t)
{
    demo::Lighting lighting;
    lighting.to_light = Vec3(static_cast<f32>(Cos(t * 0.8)), 0.6f, static_cast<f32>(Sin(t * 0.8)));
    lighting.intensity = 0.9f;
    lighting.ambient = Vec3(0.12f, 0.12f, 0.14f);
    return lighting;
}

// The cube's texture and sampler: the checkerboard from assets/checker.rtex (every mip level stored in the file), or
// a procedural one with GPU-generated mips if the file is missing or unusable.
struct CubeTexture
{
    TextureHandle texture;
    SamplerHandle sampler;

    bool Create(Device* device)
    {
        const io::Path asset = io::Path(StringView(vse::build_paths::RHI_DEMO_ASSET_DIR)).Join("checker.rtex");
        demo::RtexImage image;
        if (demo::ReadRtex(asset, &image).Ok())
        {
            texture = demo::CreateTextureFromRtex(device, image, "checker.rtex");
        }
        if (!texture.IsValid())
        {
            RhiLogV(LogVerbosity::Warn, "rhi_demo: %.*s could not be loaded; using a procedural checkerboard",
                    static_cast<int>(asset.View().Length()), asset.View().Data());
            texture = demo::CreateSampledTexture(device,
                                                 demo::Checkerboard(256, 32, {235, 200, 90, 255}, {40, 60, 120, 255}),
                                                 Format::RGBA8_SRGB, true, "checker");
        }
        SamplerDesc sd;  // trilinear, repeat
        sd.max_anisotropy = 16.0f;
        sd.debug_name = "cube sampler";
        sampler = device->CreateSampler(sd);
        return texture.IsValid() && sampler.IsValid();
    }
    void Destroy(Device* device)
    {
        if (sampler.IsValid())
        {
            device->DestroySampler(sampler);
        }
        if (texture.IsValid())
        {
            device->DestroyTexture(texture);
        }
        sampler = {};
        texture = {};
    }
};

// A depth texture that follows the size of what it is used with.
class DepthBuffer
{
public:
    // Makes sure a depth texture of `width` x `height` exists, replacing a differently sized one (the old one is
    // destroyed by the device once the GPU has finished with it). Returns false if it could not be created.
    bool Ensure(Device* device, u32 width, u32 height)
    {
        if (texture_.IsValid() && width == width_ && height == height_)
        {
            return true;
        }
        Destroy(device);
        TextureDesc td;
        td.width = width;
        td.height = height;
        td.format = device->Caps().depth_format;
        td.usage = TextureUsage::DepthAttachment;
        td.debug_name = "depth";
        texture_ = device->CreateTexture(td);
        width_ = width;
        height_ = height;
        return texture_.IsValid();
    }
    void Destroy(Device* device)
    {
        if (texture_.IsValid())
        {
            device->DestroyTexture(texture_);
            texture_ = {};
        }
    }
    TextureHandle Texture() const { return texture_; }

private:
    TextureHandle texture_;
    u32 width_ = 0;
    u32 height_ = 0;
};

// Everything the demo creates besides the device and the swapchain.
struct Scene
{
    demo::CubeRenderer cube;
    CubeTexture texture;
    DepthBuffer depth;
    UniquePtr<UniformRing> ring;

    bool Create(Device* device, Format color_format)
    {
        demo::CubeOptions options;
        options.color_format = color_format;
        options.depth_format = device->Caps().depth_format;
        options.lit = true;
        ring = MakeUnique<UniformRing>(device, 4096);
        if (!ring->Valid() || !texture.Create(device) || !cube.Create(device, options))
        {
            return false;
        }
        cube.SetTexture(texture.texture, texture.sampler);
        return true;
    }
    // Idle the GPU first.
    void Destroy(Device* device)
    {
        cube.Destroy();
        texture.Destroy(device);
        depth.Destroy(device);
        ring.Reset();  // the ring owns a buffer: it goes before the device
    }
};

// Records the whole frame into `color`: clear, the lit cube, and `final_state` for the color image.
bool RecordFrame(CommandList* list, Scene* scene, TextureHandle color, u32 width, u32 height, const f32 background[4],
                 const OrbitCamera& camera, const demo::Lighting& lighting, ResourceState final_state)
{
    scene->cube.Prepare(list);
    list->Barrier(color, ResourceState::Undefined, ResourceState::ColorAttachment);
    list->Barrier(scene->depth.Texture(), ResourceState::Undefined, ResourceState::DepthAttachment);
    RenderingDesc pass;
    pass.color_count = 1;
    pass.color[0].texture = color;
    for (int i = 0; i < 4; ++i)
    {
        pass.color[0].clear_color[i] = background[i];
    }
    pass.depth.texture = scene->depth.Texture();
    pass.depth.store = StoreOp::DontCare;  // read by nothing after the pass
    list->BeginRendering(pass);
    const Mat4 projection = demo::PerspectiveVulkan(0.7853982f, static_cast<f32>(width) / static_cast<f32>(height),
                                                    0.1f, 20.0f);
    const bool drawn = scene->cube.DrawLit(list, scene->ring.Get(), projection * camera.View(), Mat4::Identity(),
                                           lighting, width, height);
    list->EndRendering();
    if (final_state != ResourceState::ColorAttachment)
    {
        list->Barrier(color, ResourceState::ColorAttachment, final_state);
    }
    return drawn;
}

// Parses a whole non-negative number that fits in u32 (so a mistyped fault is a usage error, not "inject nothing").
bool ParseCount(StringView text, long* out)
{
    char copy[32];
    FormatTo(copy, sizeof(copy), "%.*s", static_cast<int>(text.Length()), text.Data());
    char* end = nullptr;
    const long value = CStrToLong(copy, &end, 10);
    if (text.Length() >= sizeof(copy) || end == copy || *end != '\0' || value < 0 || value > 0x7fffffffL)
    {
        return false;
    }
    *out = value;
    return true;
}

const char kUsageFormat[] =
    "usage: %s [--backend wayland|x11|win32|cocoa] [--frames N] [--screenshot out.ppm] [--no-vsync] [--validation]\n"
    "       [--inject-device-loss FRAME] [--inject-oom N] [--gpu ID|INDEX|NAME] [--list-gpus]\n"
    "  --backend B       display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "  --frames N        stop after N frames (also RHI_DEMO_FRAMES=N)\n"
    "  --screenshot P    render offscreen, no window, and write the last frame to P (a binary PPM)\n"
    "  --no-vsync        present without waiting for the display\n"
    "  --gpu G           the GPU to use: an id from --list-gpus, an index, or part of the name\n"
    "  --list-gpus       print the GPUs and exit\n"
    "  --validation      enable the validation layer with synchronization validation\n"
    "  --inject-device-loss F  fault injection: lose the GPU device at frame F (exit code 3)\n"
    "  --inject-oom N    fault injection: fail device-memory allocation number N and every one after it\n";

const os::CommandLineOption kCliOptions[] = {{"gpu", true},         {"list-gpus", false},         {"no-vsync", false},
                                             {"validation", false}, {"inject-device-loss", true}, {"inject-oom", true}};

app::ApplicationDesc Desc()
{
    static char usage_text[2048];
    FormatTo(usage_text, sizeof(usage_text), kUsageFormat, "PROGRAM");
    app::ApplicationDesc desc;
    desc.name = "rhi_demo";
    desc.headless_option = false;
    desc.usage = usage_text;
    desc.options = vse::Span<const os::CommandLineOption>(kCliOptions, sizeof(kCliOptions) / sizeof(kCliOptions[0]));
    desc.width = 960;
    desc.height = 540;
    desc.drawing = app::DrawingLevel::Device;  // the demo records its own frames
    desc.screenshot_width = kShotSize;
    desc.screenshot_height = kShotSize;
    desc.screenshot_format = Format::RGBA8_UNorm;
    desc.screenshot_frames = 1;
    return desc;
}

class RhiDemo final : public app::Application
{
public:
    RhiDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    bool OnCommandOnly(i32* exit_code) override;
    void OnDeviceSetup(DeviceCreateInfo& info) override
    {
        info.faults.lose_device_at_frame = static_cast<u32>(inject_device_loss_);
        info.faults.fail_allocations_from = static_cast<u32>(inject_oom_);
    }
    bool OnStart() override;
    jobs::Scheduler::Config OnSchedulerConfig() override
    {
        jobs::Scheduler::Config config;
        config.pin = false;  // a demo shares the machine
        return config;
    }
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(vse::Span<const byte>, u32, u32) override
    {
        RhiLogV(LogVerbosity::Info, "rhi_demo: wrote %s", ScreenshotPath());
        return true;
    }
    void OnShutdown() override;

private:
    static f64 Now() { return static_cast<f64>(os::MonotonicTimeNanos()) * 1e-9; }
    // Ends the run, or, in a window after a drawing failure that leaves the device usable, only marks it failed.
    void Stop(i32 code)
    {
        failed_ = true;
        Quit(code);
    }

    Scene scene_;
    OrbitCamera camera_;
    long inject_device_loss_ = 0;  // lose the device at this frame (fault injection), 0 = never
    long inject_oom_ = 0;          // fail device-memory allocations from the Nth on (fault injection), 0 = never
    bool list_gpus_ = false;
    bool dragging_ = false;
    bool failed_ = false;
    f64 drag_x_ = 0.0;
    f64 drag_y_ = 0.0;
    f64 start_ = 0.0;
    f64 window_start_ = 0.0;
    u64 window_frames_ = 0;
    long frames_ = 0;  // pictures drawn
    long rss_at_start_ = 0;
};

bool RhiDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    const auto usage_error = []
    {
        out::PrintError(kUsageFormat, "rhi_demo");
        return false;
    };
    if (line.ArgCount() != 0)
    {
        return usage_error();
    }
    StringView value;
    const char* frames_env = os::GetEnvironment("RHI_DEMO_FRAMES");
    if (frames_env != nullptr && !line.TryGetOption("frames", value))
    {
        const long frames = CStrToLong(frames_env);
        SetFrames(frames > 0 ? static_cast<u64>(frames) : Frames());
    }
    list_gpus_ = line.HasFlag("list-gpus");
    if (line.TryGetOption("inject-device-loss", value) && !ParseCount(value, &inject_device_loss_))
    {
        return usage_error();
    }
    if (line.TryGetOption("inject-oom", value) && !ParseCount(value, &inject_oom_))
    {
        return usage_error();
    }
    // The flags of this program that are settings: put them into the settings, so --list-settings and --save-settings
    // show them.
    if (line.HasFlag("no-vsync"))
    {
        Settings().SetLegacy("renderer.present_mode", "immediate", "--no-vsync");
    }
    if (line.HasFlag("validation"))
    {
        Settings().SetLegacy("renderer.validation", "on", "--validation");
        Settings().SetLegacy("renderer.sync_validation", "true", "--validation");
    }
    if (line.TryGetOption("gpu", value))
    {
        const String<HeapAllocator> gpu(HeapAllocator::Default(), value);
        Settings().SetLegacy("renderer.adapter", gpu.CStr(), "--gpu");
    }
    return true;
}

// --list-gpus: prints the GPUs a device of the chosen backend can be made on, one per line.
bool RhiDemo::OnCommandOnly(i32* exit_code)
{
    if (!list_gpus_)
    {
        return false;
    }
    DeviceCreateInfo info;
    Settings().FillDeviceCreateInfo(&info);  // the backend
    char why[256] = {};
    const BackendDescriptor* backend = ResolveBackend(info.backend, why, sizeof(why));
    if (backend == nullptr)
    {
        out::PrintError("rhi_demo: cannot list the GPUs: %s\n", why);
        *exit_code = kExitFailure;
        return true;
    }
    AdapterList list;
    if (!EnumerateAdapters(info, &list))
    {
        out::PrintError("rhi_demo: cannot list the %s GPUs\n", backend->name);
        *exit_code = kExitFailure;
        return true;
    }
    out::Print("backend %s\n", backend->name);
    static const char* const kKinds[] = {"other", "software", "virtual", "integrated", "discrete"};
    out::Print("%u GPU(s):\n", list.count);
    for (u32 i = 0; i < list.count; ++i)
    {
        const AdapterInfo& a = list.items[i];
        out::Print("  %u  %s  %s  (%s, %llu MiB, driver %s)%s%s\n", i, a.id, a.name, kKinds[static_cast<usize>(a.kind)],
                   static_cast<unsigned long long>(a.dedicated_memory_bytes >> 20), a.driver,
                   a.suitable ? "" : "  unsuitable: ",
                   a.suitable ? "" : (a.unsuitable_reason != nullptr ? a.unsuitable_reason : "?"));
    }
    *exit_code = 0;
    return true;
}

bool RhiDemo::OnStart()
{
    Device* device = Gpu().Device();
    const Format format = Window() != nullptr ? Gpu().Swapchain()->ImageFormat() : Format::RGBA8_UNorm;
    if ((Window() != nullptr || scene_.depth.Ensure(device, kShotSize, kShotSize)) && scene_.Create(device, format))
    {
        start_ = window_start_ = Now();
        return true;
    }
    RhiLogV(LogVerbosity::Error, "rhi_demo: could not create the cube");
    device->WaitIdle();
    scene_.Destroy(device);
    return false;
}

// The camera: arrow keys, left-button drag and the wheel.
void RhiDemo::OnFrame(f64 seconds)
{
    if (Window() == nullptr)
    {
        return;
    }
    const f32 dt = static_cast<f32>(seconds < 0.1 ? seconds : 0.1);  // a stall must not fling the camera
    const os::InputState& input = InputNow();
    const os::KeyboardState& keys = input.keyboard;
    camera_.Rotate(((keys.IsDown(os::Key::Right) ? 1.0f : 0.0f) - (keys.IsDown(os::Key::Left) ? 1.0f : 0.0f)) * 1.5f *
                       dt,
                   ((keys.IsDown(os::Key::Up) ? 1.0f : 0.0f) - (keys.IsDown(os::Key::Down) ? 1.0f : 0.0f)) * 1.0f * dt);
    if (input.IsMouseDown(os::kMouseLeft))
    {
        if (dragging_)
        {
            camera_.Rotate(static_cast<f32>(input.mouse_x - drag_x_) * -0.01f,
                           static_cast<f32>(input.mouse_y - drag_y_) * 0.01f);
        }
        dragging_ = true;
        drag_x_ = input.mouse_x;
        drag_y_ = input.mouse_y;
    }
    else
    {
        dragging_ = false;
    }
    camera_.Zoom(static_cast<f32>(input.scroll_dy) * 0.3f);
}

// One frame, from BeginFrame to Present, with the camera as it is. It is also called while the system holds the thread
// in its own loop (the user dragging the window's frame), so the picture follows the size while the frame is dragged.
void RhiDemo::OnRender(f32)
{
    if (Frames() != 0 && static_cast<u64>(frames_) >= Frames())
    {
        return;  // --frames is a number of pictures, neither more nor fewer
    }
    const bool shot = Window() == nullptr;
    Device& device = *Gpu().Device();
    Swapchain* swapchain = Gpu().Swapchain();
    const f64 time = shot ? 0.5 : Now() - start_;
    device.BeginFrame();
    if (device.DeviceLost())
    {
        RhiLogV(LogVerbosity::Error, "rhi_demo: the GPU device was lost; stopping");
        device.EndFrame();
        Stop(kExitDeviceLost);
        return;
    }
    if (!shot)
    {
        const SwapchainStatus acquired = swapchain->Acquire();
        if (acquired == SwapchainStatus::Lost)
        {
            RhiLogV(LogVerbosity::Error, "rhi_demo: the swapchain was lost");
            device.EndFrame();
            Stop(kExitFailure);
            return;
        }
        if (acquired == SwapchainStatus::Minimized)
        {
            device.EndFrame();
            ++frames_;  // an unpresentable surface still counts toward --frames, so automation terminates
            os::SleepNanos(10 * 1000 * 1000);
            return;
        }
        if (!scene_.depth.Ensure(&device, swapchain->Width(), swapchain->Height()))
        {  // follows a resize
            RhiLogV(LogVerbosity::Error, "rhi_demo: could not create the depth buffer");
            device.EndFrame();
            Stop(kExitFailure);
            return;
        }
    }
    const u32 width = shot ? kShotSize : swapchain->Width();
    const u32 height = shot ? kShotSize : swapchain->Height();
    f32 background[4] = {0.05f, 0.05f, 0.05f, 1.0f};
    if (!shot)
    {
        BackgroundAt(time, background);
    }
    scene_.ring->BeginFrame();
    CommandList* list = device.CreateCommandList();
    list->Begin();
    // The screenshot's camera and light are fixed: no input reaches a run without a window.
    const bool drawn = RecordFrame(list, &scene_, shot ? Gpu().Target() : swapchain->CurrentTexture(), width, height,
                                   background, camera_, LightAt(time),
                                   shot ? ResourceState::CopySrc : ResourceState::Present);
    list->End();
    scene_.ring->Flush();
    CommandList* lists[] = {list};
    if (device.Submit(lists, 1) != 0)
    {
        scene_.cube.Submitted();
    }
    device.EndFrame();
    ++frames_;
    if (!drawn)
    {
        RhiLogV(LogVerbosity::Error, "rhi_demo: the cube could not be drawn");
        if (shot)
        {
            Stop(kExitFailure);
            return;
        }
        failed_ = true;
        Fail();
    }
    if (shot)
    {
        if (device.DeviceLost())
        {  // lost during this frame's submit: there may be no further BeginFrame to notice
            RhiLogV(LogVerbosity::Error, "rhi_demo: the GPU device was lost; stopping");
            Stop(kExitDeviceLost);
            return;
        }
        Gpu().TargetDrawn();
        return;
    }
    if (swapchain->Present() == SwapchainStatus::Lost)
    {
        RhiLogV(LogVerbosity::Error, "rhi_demo: the swapchain was lost while presenting");
        Stop(kExitFailure);
        return;
    }
    ++window_frames_;
    if (rss_at_start_ == 0 && frames_ >= kMemoryCheckStart)
    {
        rss_at_start_ = static_cast<long>(os::ResidentMemoryKiB());
    }
    const f64 now = Now();
    if (now - window_start_ >= 1.0)
    {
        RhiLogV(LogVerbosity::Info, "rhi_demo: %llu frames, %.3f ms/frame",
                static_cast<unsigned long long>(window_frames_),
                (now - window_start_) * 1000.0 / static_cast<f64>(window_frames_));
        window_start_ = now;
        window_frames_ = 0;
    }
}

void RhiDemo::OnShutdown()
{
    // A run of a few hundred frames or more must not grow in memory (a leak per frame would).
    if (Window() != nullptr && !failed_ && Frames() >= static_cast<u64>(kMemoryCheckFrames))
    {
        if (rss_at_start_ == 0)
        {
            RhiLogV(LogVerbosity::Warn, "rhi_demo: the memory check did not run (fewer than %ld frames were drawn)",
                    kMemoryCheckStart);
        }
        else
        {
            const long rss_at_end = static_cast<long>(os::ResidentMemoryKiB());
            RhiLogV(LogVerbosity::Info, "rhi_demo: resident memory %ld KiB at frame %ld, %ld KiB at frame %ld",
                    rss_at_start_, kMemoryCheckStart, rss_at_end, frames_);
            if (rss_at_end - rss_at_start_ > kMemoryGrowthLimitKiB)
            {
                RhiLogV(LogVerbosity::Error, "rhi_demo: memory grew by %ld KiB over the run",
                        rss_at_end - rss_at_start_);
                Fail();
            }
        }
    }
    // Shutdown order: idle the GPU, then the scene; the swapchain and the device go with the application.
    Gpu().Device()->WaitIdle();
    scene_.Destroy(Gpu().Device());
}

}  // namespace

// The program's entry point (platform/entry_point.h): ENGINE_WINDOWED_PROGRAM at the end of the file makes it `main` on
// Linux and `wWinMain` (the Windows subsystem, no console window of its own) on Windows.
int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);  // the frame-time line is Info
    RhiDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
