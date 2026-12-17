// navigation_demo: the navigation module's demonstration level. In a window it draws the level, the navigation mesh's
// outline (the module's own debug draw), the door and the crate (obstacles the tile cache carves around) and the 200
// plaza agents and eight walkers, coloured by what each is doing; `--screenshot` draws the same offscreen; `--headless`
// steps the scene without a GPU and prints the state hash, which is the same at any thread count. See README.md.
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "cstr/format.h"
#include "cstr/number.h"
#include "debug/program_setup.h"
#include "io/file.h"
#include "io/file_system.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "nav_demo_scene.h"
#include "nav_demo_world.h"
#include "os/command_line.h"
#include "os/console.h"
#include "os/os.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "platform/window_host.h"
#include "renderer/device_resources.h"
#include "renderer/render_settings.h"
#include "renderer/renderer.h"
#include "renderer/scene_frame.h"
#include "renderer/shared_settings.h"
#include "rhi/adapter.h"
#include "rhi/backend_registry.h"
#include "rhi/backends/backends.h"
#include "rhi/device_host.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "settings_main.h"
#include "textures.h"
#include "build_paths.h"

using namespace vse;
using namespace vse::rhi;
using namespace vse::renderer;

namespace
{

constexpr int kExitOk = 0;
constexpr int kExitFailure = 1;
constexpr int kExitUsage = 2;
constexpr int kExitDeviceLost = 3;

constexpr u32 kShotWidth = 1280;
constexpr u32 kShotHeight = 720;
constexpr f32 kStepSeconds = 1.0f / 30.0f;  // the world's fixed step

struct Options
{
    long frames = 0;  // steps of the world; 0: until the window closes (headless: 900)
    const char* screenshot = nullptr;
    const char* backend = "auto";
    long threads = 2;
    long agents = 200;
    bool headless = false;
    bool hash_only = false;
    bool paused = false;
};

double NowSeconds()
{
    return static_cast<double>(os::MonotonicTimeNanos()) * 1e-9;
}

demo::DemoSettings* g_demo_settings = nullptr;

DeviceCreateInfo DeviceInfo()
{
    DeviceCreateInfo info;
    g_demo_settings->FillDeviceCreateInfo(&info);
    return info;
}

SceneFrameSetup SetupFor(const Options& options, Device* device, Swapchain* swapchain)
{
    SceneFrameSetup fs;
    fs.device = device;
    fs.swapchain = swapchain;
    fs.max_objects = static_cast<u32>(options.agents) + 32;
    fs.max_lights = 8;
    fs.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
    return fs;
}

bool WritePpm(const char* path, u32 width, u32 height, const Vector<byte>& rgba)
{
    io::Path file;
    return io::Path::Parse(StringView(path), io::NativePathStyle(), &file) &&
           demo::WritePpm(file, width, height, rgba.Data()).Ok();
}

// The text of the overlay: the frame, the agents by state and the key help.
void SetStatus(SceneFrame* frame, nav_demo::DemoWorld* world, const nav_demo_view::NavScene& scene, bool paused)
{
    char status[256];
    FormatTo(status, sizeof(status),
             "frame %u%s   %u agents: %u moving, %u arrived, %u waiting, %u blocked   %u mesh lines   door %s",
             static_cast<unsigned>(world->Frame()), paused ? " (paused)" : "",
             static_cast<unsigned>(world->AgentCount()),
             static_cast<unsigned>(world->CountState(nav::CrowdState::Moving)),
             static_cast<unsigned>(world->CountState(nav::CrowdState::Arrived)),
             static_cast<unsigned>(world->CountState(nav::CrowdState::Waiting)),
             static_cast<unsigned>(world->CountState(nav::CrowdState::Blocked)),
             static_cast<unsigned>(scene.OutlineLines()), world->DoorShut() ? "shut" : "open");
    frame->SetOverlay(true, StringView("navigation_demo   Space pause, arrows turn and zoom, O outline"),
                      StringView(status));
}

int RunHeadless(const Options& options)
{
    nav_demo::DemoWorld world(static_cast<usize>(options.threads), static_cast<u32>(options.agents));
    const long frames = options.frames > 0 ? options.frames : 900;
    if (!options.hash_only)
    {
        out::Print("baked %u tiles in %.3f s; %u agents\n", static_cast<unsigned>(world.TileCount()),
                   world.BakeSeconds(), static_cast<unsigned>(world.AgentCount()));
    }
    for (long f = 0; f < frames; ++f)
    {
        world.Step();
        if (!options.hash_only && (f + 1) % 100 == 0)
        {
            out::Print("frame %u: hash %016llx\n", static_cast<unsigned>(f + 1),
                       static_cast<unsigned long long>(world.Hash()));
        }
    }
    if (options.hash_only)
    {
        out::Print("%016llx\n", static_cast<unsigned long long>(world.Hash()));
        return kExitOk;
    }
    out::Print("done: %u frames, %u agents: %u arrived, %u moving, %u waiting, %u blocked, %u failed; hash %016llx\n",
               static_cast<unsigned>(frames), static_cast<unsigned>(world.AgentCount()),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Arrived)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Moving)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Waiting)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Blocked)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Failed)),
               static_cast<unsigned long long>(world.Hash()));
    return kExitOk;
}

int RunScreenshot(const Options& options, const RenderSettings& settings)
{
    char adapter_buffer[64];
    DeviceCreateInfo device_info;
    MakeDeviceCreateInfo(settings, DeviceInfo(), adapter_buffer, &device_info);
    DevicePtr device = CreateDevice(device_info);
    if (device == nullptr)
    {
        RhiLogV(LogVerbosity::Error, "navigation_demo: no %s device", demo::BackendLabel(device_info.backend));
        return kExitFailure;
    }
    TextureDesc td;
    td.width = kShotWidth;
    td.height = kShotHeight;
    td.format = Format::RGBA8_SRGB;
    td.usage = TextureUsage::ColorAttachment | TextureUsage::CopySrc;
    const TextureHandle target = device->CreateTexture(td);
    int exit_code = kExitFailure;
    {
        nav_demo::DemoWorld world(static_cast<usize>(options.threads), static_cast<u32>(options.agents));
        SceneFrame frame;
        nav_demo_view::NavScene scene;
        const SceneFrameSetup fs = SetupFor(options, device.Get(), nullptr);
        nav_demo_view::ViewOptions vo;
        vo.max_agents = static_cast<u32>(options.agents) + 16;
        if (target.IsValid() && frame.Create(fs) &&
            scene.Create(device.Get(), frame.Materials(), frame.Templates(), &world, vo))
        {
            const long steps = options.frames > 0 ? options.frames : 150;
            for (long i = 0; i < steps; ++i)
            {
                world.Step();
            }
            scene.Update(&world);
            FrameTarget ft;
            ft.texture = target;
            ft.width = kShotWidth;
            ft.height = kShotHeight;
            ft.format = Format::RGBA8_SRGB;
            ft.initial = ResourceState::Undefined;
            ft.final_state = ResourceState::CopySrc;
            FrameStatus status = FrameStatus::Ok;
            for (u32 i = 0; i < 2 && status == FrameStatus::Ok; ++i)
            {
                Camera camera = scene.Camera(0.5f, 105.0f,
                                             static_cast<f32>(kShotWidth) / static_cast<f32>(kShotHeight));
                frame.SetTime(static_cast<f32>(i) * kStepSeconds, kStepSeconds);
                SetStatus(&frame, &world, scene, false);
                status = frame.Render(&scene.Scene(), &camera, &ft);
                ft.initial = ResourceState::CopySrc;
            }
            Vector<byte> pixels;
            pixels.Resize(static_cast<usize>(kShotWidth) * kShotHeight * 4);
            device->WaitIdle();
            if (status == FrameStatus::DeviceLost || device->DeviceLost())
            {
                RhiLogV(LogVerbosity::Error, "navigation_demo: the GPU device was lost; stopping");
                exit_code = kExitDeviceLost;
            }
            else if (status != FrameStatus::Ok)
            {
                RhiLogV(LogVerbosity::Error, "navigation_demo: a frame failed: %s", frame.LastError());
            }
            else if (!device->ReadbackTexture(target, 0, 0, pixels.Data(), pixels.Size(), ResourceState::CopySrc))
            {
                RhiLogV(LogVerbosity::Error, "navigation_demo: could not read the image back");
            }
            else if (!WritePpm(options.screenshot, kShotWidth, kShotHeight, pixels))
            {
                RhiLogV(LogVerbosity::Error, "navigation_demo: could not write %s", options.screenshot);
            }
            else
            {
                RhiLogV(LogVerbosity::Info,
                        "navigation_demo: wrote %s (%u agents, %u objects drawn, %u mesh lines, %ld steps)",
                        options.screenshot, static_cast<unsigned>(world.AgentCount()),
                        static_cast<unsigned>(scene.ObjectCount()), static_cast<unsigned>(scene.OutlineLines()), steps);
                exit_code = kExitOk;
            }
        }
        else
        {
            RhiLogV(LogVerbosity::Error, "navigation_demo: could not create the target or the scene");
        }
        device->WaitIdle();
        scene.Destroy();
        frame.Destroy();
    }
    if (target.IsValid())
    {
        device->DestroyTexture(target);
    }
    device.Reset();
    return exit_code;
}

int RunWindow(const Options& options, const RenderSettings& settings)
{
    os::InputState input;
    os::PlatformWindowHost window_host;
    if (!window_host.Open(os::ParseWindowBackend(StringView(options.backend)), "navigation_demo", 1280, 720, &input))
    {
        RhiLogV(LogVerbosity::Error, "navigation_demo: could not open a window");
        return kExitFailure;
    }
    os::Window* window = window_host.Get();
    DeviceCreateInfo base = DeviceInfo();
    base.window = window;
    char adapter_buffer[64];
    DeviceCreateInfo info;
    MakeDeviceCreateInfo(settings, base, adapter_buffer, &info);
    DeviceResources registry;
    DeviceHost host;
    host.AddObserver(&registry, 0);
    if (!host.Create(info, MakeSwapchainDesc(settings)))
    {
        RhiLogV(LogVerbosity::Error, "navigation_demo: no %s device can present to this window (%s)",
                demo::BackendLabel(info.backend), host.LastError());
        return kExitFailure;
    }
    int exit_code = kExitOk;
    {
        nav_demo::DemoWorld world(static_cast<usize>(options.threads), static_cast<u32>(options.agents));
        SceneFrame frame;
        nav_demo_view::NavScene scene;
        nav_demo_view::ViewOptions vo;
        vo.max_agents = static_cast<u32>(options.agents) + 16;
        vo.resources = &registry;
        SceneFrameSetup fs = SetupFor(options, host.GetDevice(), host.GetSwapchain());
        fs.resources = &registry;
        fs.host = &host;
        fs.create_info = base;
        fs.initial_settings = &settings;
        fs.window = window;
        if (!frame.Create(fs) || !scene.Create(host.GetDevice(), frame.Materials(), frame.Templates(), &world, vo))
        {
            RhiLogV(LogVerbosity::Error, "navigation_demo: could not create the scene");
            host.GetDevice()->WaitIdle();
            exit_code = kExitFailure;
        }
        else
        {
            Renderer& renderer = *frame.GetRenderer();
            struct ResetParts
            {
                SceneFrame* frame;
                nav_demo_view::NavScene* scene;
            } parts{&frame, &scene};
            renderer.SetResetCallbacks([](void*, const char*) {},
                                       [](void* user, bool)
                                       {
                                           auto* p = static_cast<ResetParts*>(user);
                                           Renderer* r = p->frame->GetRenderer();
                                           p->scene->Rebind(r->GetDevice());
                                           if (r->GetDevice() != nullptr)
                                           {
                                               p->frame->Rebind(r->GetDevice(), r->GetSwapchain());
                                           }
                                       },
                                       &parts);
            RhiLogV(LogVerbosity::Info, "navigation_demo keys: Space pause, Left/Right turn, Up/Down zoom, O outline");
            const double start = NowSeconds();
            double previous = start;
            double window_start = start;
            double owed = 0.0;
            u64 window_frames = 0;
            long steps = 0;
            f32 angle = 0.5f;
            f32 distance = 105.0f;
            bool paused = options.paused;
            bool outline = true;
            bool stop = false;
            bool previous_space = false;
            bool previous_o = false;
            auto draw = [&]()
            {
                if (stop || (options.frames > 0 && steps >= options.frames))
                {
                    return;
                }
                const double now_time = NowSeconds();
                const f32 dt = static_cast<f32>(now_time - previous < 0.1 ? now_time - previous : 0.1);
                previous = now_time;
                const bool space = input.keyboard.IsDown(os::Key::Space);
                if (space && !previous_space)
                {
                    paused = !paused;
                }
                previous_space = space;
                const bool o_key = input.keyboard.IsDown(os::Key::O);
                if (o_key && !previous_o)
                {
                    outline = !outline;
                    scene.SetOutline(outline);
                }
                previous_o = o_key;
                if (input.keyboard.IsDown(os::Key::Left))
                {
                    angle -= dt;
                }
                if (input.keyboard.IsDown(os::Key::Right))
                {
                    angle += dt;
                }
                if (input.keyboard.IsDown(os::Key::Up))
                {
                    distance = distance - 40.0f * dt > 20.0f ? distance - 40.0f * dt : 20.0f;
                }
                if (input.keyboard.IsDown(os::Key::Down))
                {
                    distance = distance + 40.0f * dt < 220.0f ? distance + 40.0f * dt : 220.0f;
                }
                if (!paused)
                {
                    owed += static_cast<double>(dt);
                    u32 made = 0;
                    while (owed >= static_cast<double>(kStepSeconds) && made < 4)
                    {
                        world.Step();
                        owed -= static_cast<double>(kStepSeconds);
                        ++made;
                        ++steps;
                    }
                    if (made == 4)
                    {
                        owed = 0.0;  // the picture fell behind: drop the time instead of chasing it
                    }
                }
                scene.Update(&world);
                rhi::Swapchain* swapchain = renderer.GetSwapchain();
                const f32 aspect = swapchain != nullptr && swapchain->Height() > 0
                                       ? static_cast<f32>(swapchain->Width()) / static_cast<f32>(swapchain->Height())
                                       : 1.0f;
                Camera camera = scene.Camera(angle, distance, aspect);
                frame.SetTime(static_cast<f32>(now_time - start), dt);
                if (window_frames % 15 == 0)
                {
                    SetStatus(&frame, &world, scene, paused);
                }
                const FrameStatus status = frame.Render(&scene.Scene(), &camera, nullptr);
                if (status == FrameStatus::DeviceLost)
                {
                    if (renderer.IsBroken())
                    {
                        RhiLogV(LogVerbosity::Error, "navigation_demo: the GPU device was lost; stopping");
                        exit_code = kExitDeviceLost;
                        stop = true;
                    }
                    return;
                }
                if (status == FrameStatus::Failed)
                {
                    RhiLogV(LogVerbosity::Error, "navigation_demo: a frame failed: %s", frame.LastError());
                    exit_code = kExitFailure;
                    stop = true;
                    return;
                }
                if (status == FrameStatus::Skipped)
                {
                    os::SleepNanos(10 * 1000 * 1000);
                    return;
                }
                ++window_frames;
                const double now = NowSeconds();
                if (now - window_start >= 1.0)
                {
                    RhiLogV(LogVerbosity::Info, "navigation_demo: %llu frames, %.2f ms/frame, world frame %u",
                            static_cast<unsigned long long>(window_frames),
                            (now - window_start) * 1000.0 / static_cast<double>(window_frames),
                            static_cast<unsigned>(world.Frame()));
                    window_start = now;
                    window_frames = 0;
                }
            };
            using Draw = decltype(draw);
            window->SetModalLoopCallback([](void* user) { (*static_cast<Draw*>(user))(); }, &draw);
            while (!stop && !window->ShouldClose() && (options.frames <= 0 || steps < options.frames))
            {
                input.BeginFrame();
                window->PumpEvents();
                if (stop)
                {
                    break;
                }
                draw();
            }
            window->SetModalLoopCallback(nullptr, nullptr);
            if (host.GetDevice() != nullptr)
            {
                host.GetDevice()->WaitIdle();
            }
            scene.Destroy();
            frame.Destroy();
        }
    }
    host.Destroy();
    return exit_code;
}

// A whole non-negative decimal number up to `max`.
bool Number(const char* text, long* out, long max)
{
    if (*text == '\0')
    {
        return false;
    }
    long value = 0;
    for (const char* c = text; *c != '\0'; ++c)
    {
        if (*c < '0' || *c > '9' || value > max)
        {
            return false;
        }
        value = value * 10 + (*c - '0');
    }
    if (value > max)
    {
        return false;
    }
    *out = value;
    return true;
}

const char kUsageFormat[] =
    "usage: %s [--backend wayland|x11|win32|cocoa] [--frames N] [--screenshot out.ppm] [--threads N] [--agents N]\n"
    "          [--paused] [--headless] [--hash]\n"
    "  --backend B     display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "  --frames N      stop after N world steps (30 per second of simulated time)\n"
    "  --screenshot P  step N times (default 150) offscreen, no window, and write the picture to P (a binary PPM)\n"
    "  --threads N     the job scheduler's participants, 1 to 16 (default 2); the result is the same at any number\n"
    "  --agents N      the plaza crowd, 0 to 1000 (default 200)\n"
    "  --paused        start with the simulation paused (Space toggles it)\n"
    "  --headless      no window and no GPU: step N times (default 900) and print the state hash\n"
    "  --hash          with --headless, print only the final hash\n"
    "Keys: Space pause, Left/Right turn the camera, Up/Down zoom, O the mesh outline.\n";

int Usage(const char* program, int code)
{
    if (code == kExitOk)
    {
        out::Print(kUsageFormat, program);
    }
    else
    {
        out::PrintError(kUsageFormat, program);
    }
    return code;
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    ::vse::rhi::RegisterCompiledBackends();
    const vse::debug::ProgramDebugSetup debug_setup = vse::debug::StartProgramDebugging(argc, argv);
    vse::debug::RunCrashTest(debug_setup.crash_test);
    LogRhi.SetVerbosity(LogVerbosity::Info);
    demo::DemoSettings demo_settings;
    char usage_text[2048];
    const os::CommandLine<HeapAllocator> native(HeapAllocator::Default(), argc, argv);
    FormatTo(usage_text, sizeof(usage_text), kUsageFormat, native.ProgramName().Data());
    if (!demo_settings.Begin("navigation_demo", usage_text, argc, argv))
    {
        return kExitUsage;
    }
    g_demo_settings = &demo_settings;
    static const os::CommandLineOption kCliOptions[] = {{"frames", true},
                                                        {"screenshot", true},
                                                        {"backend", true},
                                                        {"threads", true},
                                                        {"agents", true},
                                                        {"paused", false},
                                                        {"headless", false},
                                                        {"hash", false},
                                                        {"help", false},
                                                        {"-h", false},
                                                        vse::debug::kCrashHandlerOption,
                                                        vse::debug::kCrashTestOption};
    const os::CommandLine<HeapAllocator> line(
        HeapAllocator::Default(), demo_settings.RestCount(), demo_settings.RestArgs(),
        vse::Span<const os::CommandLineOption>(kCliOptions, sizeof(kCliOptions) / sizeof(kCliOptions[0])));
    const char* program = line.ProgramName().Data();
    Options options;
    if (line.HasFlag("help") || line.HasFlag("-h"))
    {
        return Usage(program, kExitOk);
    }
    if (!line.Ok() || line.ArgCount() != 0)
    {
        out::PrintError("%s: %s\n", program, line.Ok() ? "unexpected argument" : line.Error().Data());
        return Usage(program, kExitUsage);
    }
    StringView value;
    if (line.TryGetOption("frames", value) && !Number(value.Data(), &options.frames, 1000000))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("threads", value) && (!Number(value.Data(), &options.threads, 16) || options.threads < 1))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("agents", value) && !Number(value.Data(), &options.agents, 1000))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("screenshot", value))
    {
        options.screenshot = value.Data();
    }
    options.paused = line.HasFlag("paused");
    options.headless = line.HasFlag("headless");
    options.hash_only = line.HasFlag("hash");
    if (options.hash_only && !options.headless)
    {
        out::PrintError("%s: --hash needs --headless\n", program);
        return Usage(program, kExitUsage);
    }
    if ((options.headless && options.screenshot != nullptr) || (options.paused && options.frames > 0))
    {
        out::PrintError("%s: --headless does not draw, and --paused never reaches --frames\n", program);
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("backend", value))
    {
        options.backend = value.Data();
    }
    {
        const int code = demo_settings.Finish();
        if (code >= 0)
        {
            return code;
        }
    }
    if (options.headless)
    {
        return RunHeadless(options);
    }
    static demo::DemoSettings::Effective effective;
    effective = demo_settings.ReadEffective();
    options.backend = effective.window_backend;
    RenderSettings settings = renderer::RenderSettingsFromSnapshot(demo_settings.GetRegistry(),
                                                                   *demo_settings.Get().Snapshot());
    if (options.screenshot != nullptr)
    {
        return RunScreenshot(options, settings);
    }
    return RunWindow(options, settings);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
