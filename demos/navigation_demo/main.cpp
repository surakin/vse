// navigation_demo: the navigation module's demonstration level. In a window it draws the level, the navigation mesh's
// outline (the module's own debug draw), the door and the crate (obstacles the tile cache carves around) and the 200
// plaza agents and eight walkers, coloured by what each is doing; `--screenshot` draws the same offscreen; `--headless`
// steps the scene without a GPU and prints the state hash, which is the same at any thread count. See README.md.
#include "app/application.h"
#include "containers/unique_ptr.h"
#include "cstr/format.h"
#include "log/output.h"
#include "nav_demo_scene.h"
#include "nav_demo_world.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "renderer/render_settings.h"
#include "rhi/rhi_log.h"
#include "build_paths.h"

using namespace vse;
using namespace vse::rhi;
using namespace vse::renderer;

namespace
{

constexpr u32 kStepsPerSecond = 30;  // the world's fixed step
constexpr u64 kHeadlessSteps = 900;

struct Options
{
    long threads = 2;
    long agents = 200;
    bool hash_only = false;
    bool paused = false;
};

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

const char kUsage[] =
    "usage: navigation_demo [--backend wayland|x11|win32|cocoa] [--screenshot out.ppm] [--threads N] [--agents N]\n"
    "          [--paused] [--headless] [--hash]\n"
    "  --backend B     display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "  --screenshot P  step N times (--frames N, default 150) offscreen, no window, and write the picture to P (a binary "
    "PPM)\n"
    "  --threads N     the job scheduler's participants, 1 to 16 (default 2); the result is the same at any number\n"
    "  --agents N      the plaza crowd, 0 to 1000 (default 200)\n"
    "  --paused        start with the simulation paused (Space toggles it)\n"
    "  --headless      no window and no GPU: step N times (--frames N, default 900) and print the state hash\n"
    "  --hash          with --headless, print only the final hash\n"
    "A step is 1/30 s of simulated time. Keys: Space pause, Left/Right turn the camera, Up/Down zoom, O the mesh "
    "outline.\n";

const os::CommandLineOption kOptions[] = {{"threads", true}, {"agents", true}, {"paused", false}, {"hash", false}};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "navigation_demo";
    desc.usage = kUsage;
    desc.options = vse::Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0]));
    desc.drawing = app::DrawingLevel::Scene;
    desc.tick_rate = kStepsPerSecond;
    desc.fixed_tick_rate = true;
    desc.screenshot_width = 1280;
    desc.screenshot_height = 720;
    desc.screenshot_frames = 150;
    return desc;
}

class NavigationDemo final : public app::Application
{
public:
    NavigationDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    jobs::Scheduler::Config OnSchedulerConfig() override;
    void OnSceneSetup(SceneFrameSetup& setup) override;
    bool OnStart() override;
    void OnDeviceReset(rhi::Device* device) override { scene_.Rebind(device); }
    void OnInput(const app::Input& input) override;
    void OnTick(const loop::TickInfo& tick, const app::Input& input) override;
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(vse::Span<const byte> rgba, u32 width, u32 height) override;
    void OnShutdown() override;

private:
    bool StepsOnly() const { return Headless() && !Screenshot(); }

    Options options_;
    UniquePtr<nav_demo::DemoWorld> world_;  // before the scene, which reads it
    nav_demo_view::NavScene scene_;
    f32 angle_ = 0.5f;
    f32 distance_ = 105.0f;
    bool outline_ = true;
    u64 steps_ = 0;
    u64 drawn_ = 0;
    f64 window_seconds_ = 0.0;
    u64 window_frames_ = 0;
};

bool NavigationDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("navigation_demo: unexpected argument\n");
        return false;
    }
    StringView value;
    if ((line.TryGetOption("threads", value) &&
         (!Number(value.Data(), &options_.threads, 16) || options_.threads < 1)) ||
        (line.TryGetOption("agents", value) && !Number(value.Data(), &options_.agents, 1000)))
    {
        out::PrintError("navigation_demo: a number is out of range\n");
        return false;
    }
    options_.paused = line.HasFlag("paused");
    options_.hash_only = line.HasFlag("hash");
    if (options_.hash_only && !StepsOnly())
    {
        out::PrintError("navigation_demo: --hash needs --headless\n");
        return false;
    }
    if (line.HasFlag("headless") && Screenshot())
    {
        out::PrintError("navigation_demo: --headless does not draw\n");
        return false;
    }
    if (StepsOnly() && Frames() == 0)
    {
        SetFrames(kHeadlessSteps);
    }
    return true;
}

jobs::Scheduler::Config NavigationDemo::OnSchedulerConfig()
{
    jobs::Scheduler::Config config;
    config.participants = static_cast<u32>(options_.threads);
    config.pin = false;
    return config;
}

void NavigationDemo::OnSceneSetup(SceneFrameSetup& setup)
{
    setup.max_objects = static_cast<u32>(options_.agents) + 32;
    setup.max_lights = 8;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
}

bool NavigationDemo::OnStart()
{
    world_ = MakeUnique<nav_demo::DemoWorld>(Jobs(), static_cast<u32>(options_.agents));
    if (StepsOnly())
    {
        if (!options_.hash_only)
        {
            out::Print("baked %u tiles in %.3f s; %u agents\n", static_cast<unsigned>(world_->TileCount()),
                       world_->BakeSeconds(), static_cast<unsigned>(world_->AgentCount()));
        }
        return true;
    }
    nav_demo_view::ViewOptions view;
    view.max_agents = static_cast<u32>(options_.agents) + 16;
    view.resources = &Gpu().Resources();
    if (!scene_.Create(Gpu().Device(), Gpu().Scene()->Materials(), Gpu().Scene()->Templates(), world_.Get(), view))
    {
        RhiLogV(LogVerbosity::Error, "navigation_demo: could not create the scene");
        return false;
    }
    if (Window() != nullptr)
    {
        SetPaused(options_.paused);
        RhiLogV(LogVerbosity::Info, "navigation_demo keys: Space pause, Left/Right turn, Up/Down zoom, O outline");
    }
    return true;
}

void NavigationDemo::OnInput(const app::Input& input)
{
    if (input.edges.Pressed(os::Key::Space))
    {
        SetPaused(!Paused());
    }
    if (input.edges.Pressed(os::Key::O))
    {
        outline_ = !outline_;
        scene_.SetOutline(outline_);
    }
}

void NavigationDemo::OnTick(const loop::TickInfo&, const app::Input&)
{
    world_->Step();
    ++steps_;
    if (StepsOnly() && !options_.hash_only && steps_ % 100 == 0)
    {
        out::Print("frame %u: hash %016llx\n", static_cast<unsigned>(steps_),
                   static_cast<unsigned long long>(world_->Hash()));
    }
}

void NavigationDemo::OnFrame(f64 seconds)
{
    if (Window() == nullptr)
    {
        return;
    }
    const f32 dt = static_cast<f32>(seconds < 0.1 ? seconds : 0.1);
    const os::KeyboardState& keyboard = InputNow().keyboard;
    angle_ += (keyboard.IsDown(os::Key::Right) ? dt : 0.0f) - (keyboard.IsDown(os::Key::Left) ? dt : 0.0f);
    if (keyboard.IsDown(os::Key::Up))
    {
        distance_ = distance_ - 40.0f * dt > 20.0f ? distance_ - 40.0f * dt : 20.0f;
    }
    if (keyboard.IsDown(os::Key::Down))
    {
        distance_ = distance_ + 40.0f * dt < 220.0f ? distance_ + 40.0f * dt : 220.0f;
    }
    ++window_frames_;
    window_seconds_ += seconds;
    if (window_seconds_ >= 1.0)
    {
        RhiLogV(LogVerbosity::Info, "navigation_demo: %llu frames, %.2f ms/frame, world frame %u",
                static_cast<unsigned long long>(window_frames_),
                window_seconds_ * 1000.0 / static_cast<f64>(window_frames_), static_cast<unsigned>(world_->Frame()));
        window_seconds_ = 0.0;
        window_frames_ = 0;
    }
}

void NavigationDemo::OnRender(f32)
{
    scene_.Update(world_.Get());
    if (drawn_++ % 15 == 0 || Screenshot())
    {
        SetStatus(Gpu().Scene(), world_.Get(), scene_, Paused());
    }
    Draw(scene_.Scene(), scene_.Camera(angle_, distance_, Gpu().AspectRatio()));
}

bool NavigationDemo::OnScreenshot(vse::Span<const byte>, u32, u32)
{
    RhiLogV(LogVerbosity::Info, "navigation_demo: wrote %s (%u agents, %u objects drawn, %u mesh lines, %llu steps)",
            ScreenshotPath(), static_cast<unsigned>(world_->AgentCount()), static_cast<unsigned>(scene_.ObjectCount()),
            static_cast<unsigned>(scene_.OutlineLines()), static_cast<unsigned long long>(steps_));
    return true;
}

void NavigationDemo::OnShutdown()
{
    if (!StepsOnly() || world_ == nullptr || ExitCode() != 0)
    {
        return;
    }
    nav_demo::DemoWorld& world = *world_;
    if (options_.hash_only)
    {
        out::Print("%016llx\n", static_cast<unsigned long long>(world.Hash()));
        return;
    }
    out::Print("done: %u frames, %u agents: %u arrived, %u moving, %u waiting, %u blocked, %u failed; hash %016llx\n",
               static_cast<unsigned>(steps_), static_cast<unsigned>(world.AgentCount()),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Arrived)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Moving)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Waiting)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Blocked)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Failed)),
               static_cast<unsigned long long>(world.Hash()));
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);
    NavigationDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
