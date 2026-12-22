// physics_demo: a flat floor with random boxes, spheres and capsules lying on it, and more of them spawning in the air
// and falling onto it. Every shape is an ECS entity (mesh, rigid body, collider, transform); the schedule steps the
// physics, propagates the transforms and mirrors the entities into the deferred renderer's scene. In a window, or
// offscreen with --screenshot. See README.md.

#include "app/application.h"
#include "cstr/number.h"
#include "log/output.h"
#include "physics_scene.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "renderer/render_settings.h"
#include "rhi/rhi_log.h"
#include "build_paths.h"

using namespace vse;
using namespace vse::rhi;
using namespace vse::renderer;
using namespace physics_demo;

namespace
{

struct Options
{
    long bodies = 160;  // the most shapes alive
    long seed = 1;
    bool paused = false;
};

bool ParseCount(const char* text, long* out, long max = 0x7fffffffL)
{
    char* end = nullptr;
    const long value = CStrToLong(text, &end, 10);
    if (end == text || *end != '\0' || value < 0 || value > max)
    {
        return false;
    }
    *out = value;
    return true;
}

const char kUsage[] =
    "usage: physics_demo [--backend wayland|x11|win32|cocoa] [--screenshot out.ppm] [--shapes N] [--seed N] [--paused]\n"
    "  --backend B     display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "  --screenshot P  simulate N ticks (--frames N, default 240) offscreen, no window, and write the last to P\n"
    "                  (a binary PPM)\n"
    "  --shapes N      the most shapes alive, 1 to 2000 (default 160); the oldest is replaced by a new one\n"
    "  --seed N        seeds the shapes, sizes, colors and places (default 1)\n"
    "  --paused        start with the simulation paused (Space toggles it)\n"
    "Keys: Space pause, Left/Right turn the camera.\n";

const os::CommandLineOption kOptions[] = {{"shapes", true}, {"seed", true}, {"paused", false}};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "physics_demo";
    desc.headless_option = false;  // it only draws
    desc.usage = kUsage;
    desc.options = vse::Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0]));
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = 960;
    desc.screenshot_height = 540;
    desc.screenshot_frames = 240;
    return desc;
}

class PhysicsDemo final : public app::Application
{
public:
    PhysicsDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    void OnSceneSetup(SceneFrameSetup& setup) override;
    bool OnStart() override;
    void OnDeviceReset(rhi::Device* device) override { scene_.Rebind(device); }
    void OnInput(const app::Input& input) override;
    void OnTick(const loop::TickInfo& tick, const app::Input& input) override;
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(vse::Span<const byte> rgba, u32 width, u32 height) override;

private:
    Options options_;
    PhysicsScene scene_;
    f32 angle_ = 0.6f;
    f64 window_seconds_ = 0.0;
    u64 window_frames_ = 0;
};

bool PhysicsDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("physics_demo: unexpected argument\n");
        return false;
    }
    StringView value;
    if ((line.TryGetOption("shapes", value) &&
         (!ParseCount(value.Data(), &options_.bodies, 2000) || options_.bodies < 1)) ||
        (line.TryGetOption("seed", value) && !ParseCount(value.Data(), &options_.seed)))
    {
        out::PrintError("physics_demo: a number is out of range\n");
        return false;
    }
    options_.paused = line.HasFlag("paused");
    return true;
}

void PhysicsDemo::OnSceneSetup(SceneFrameSetup& setup)
{
    setup.max_objects = static_cast<u32>(options_.bodies) + 16;
    setup.max_lights = 8;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
}

bool PhysicsDemo::OnStart()
{
    SceneOptions so;
    so.max_bodies = static_cast<u32>(options_.bodies);
    so.seed = static_cast<u32>(options_.seed);
    so.resources = &Gpu().Resources();
    if (!scene_.Create(Gpu().Device(), Gpu().Scene()->Materials(), Gpu().Scene()->Templates(), so))
    {
        RhiLogV(LogVerbosity::Error, "physics_demo: could not create the scene");
        return false;
    }
    if (Window() != nullptr)
    {
        SetPaused(options_.paused);
        RhiLogV(LogVerbosity::Info, "physics_demo keys: Space pause, Left/Right turn the camera");
    }
    return true;
}

void PhysicsDemo::OnInput(const app::Input& input)
{
    if (input.edges.Pressed(os::Key::Space))
    {
        SetPaused(!Paused());
    }
}

void PhysicsDemo::OnTick(const loop::TickInfo& tick, const app::Input&)
{
    // The simulated time of a screenshot is its ticks, and the camera turns slowly with them.
    if (Screenshot())
    {
        angle_ = 0.6f + 0.15f * static_cast<f32>(static_cast<f64>(tick.index) * tick.dt);
    }
    scene_.Tick(tick.dt, tick.nanos);
}

void PhysicsDemo::OnFrame(f64 seconds)
{
    if (Window() == nullptr)
    {
        return;
    }
    if (Window()->IsMinimized())
    {
        // Nothing is drawn, but the render stage still has to run: it is what ends the world's frame.
        scene_.Sync(1.0f);
    }
    const f32 dt = static_cast<f32>(seconds < 0.1 ? seconds : 0.1);
    const os::KeyboardState& keyboard = InputNow().keyboard;
    const bool left = keyboard.IsDown(os::Key::Left);
    const bool right = keyboard.IsDown(os::Key::Right);
    angle_ += (right ? dt : 0.0f) - (left ? dt : 0.0f);
    if (!Paused() && !left && !right)
    {
        angle_ += 0.08f * dt;  // the camera drifts around the floor
    }
    ++window_frames_;
    window_seconds_ += seconds;
    if (window_seconds_ >= 1.0)
    {
        RhiLogV(LogVerbosity::Info, "physics_demo: %llu frames, %.2f ms/frame, %u shapes, %llu steps",
                static_cast<unsigned long long>(window_frames_),
                window_seconds_ * 1000.0 / static_cast<f64>(window_frames_), scene_.BodyCount(),
                static_cast<unsigned long long>(scene_.PhysicsSteps()));
        window_seconds_ = 0.0;
        window_frames_ = 0;
    }
}

void PhysicsDemo::OnRender(f32 alpha)
{
    scene_.Sync(alpha);
    Draw(scene_.Scene(), PhysicsScene::Camera(angle_, Gpu().AspectRatio()));
}

bool PhysicsDemo::OnScreenshot(vse::Span<const byte>, u32, u32)
{
    if (scene_.LowestBodyY() < -1.0f)
    {
        RhiLogV(LogVerbosity::Error, "physics_demo: a shape fell through the floor (y = %.2f)",
                static_cast<f64>(scene_.LowestBodyY()));
        return false;
    }
    RhiLogV(LogVerbosity::Info, "physics_demo: wrote %s (%u shapes, %u objects drawn, %llu physics steps)",
            ScreenshotPath(), scene_.BodyCount(), scene_.ObjectCount(),
            static_cast<unsigned long long>(scene_.PhysicsSteps()));
    return true;
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);
    PhysicsDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
