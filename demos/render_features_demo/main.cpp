// render_features_demo: a 2048 x 2048 terrain under a cube map sky, a forest of 200,000 instanced trees (an instance
// hierarchy with levels of detail and a distant stand-in) scattered on it by ray casts, instanced rocks, a character
// walking on the height field and bodies rolling on it. The overlay shows the draw counts, the cull counters and the
// frame time. See README.md.
//
//   render_features_demo [--frames N] [--sky procedural|cube] [--backend B]      a window
//   render_features_demo --screenshot out.ppm [--frames N] [--sky ...]           draws offscreen, writes the last frame
//   render_features_demo --headless [--steps N] [--threads N] [--trees N]         physics and visible-list hashes

#include "app/application.h"
#include "containers/array.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "cstr/number.h"
#include "features_gpu.h"
#include "features_world.h"
#include "io/file.h"
#include "io/path.h"
#include "jobs/scheduler.h"
#include "log/output.h"
#include "os/command_line.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "string/string.h"
#include "textures.h"
#include "build_paths.h"

using namespace vse;
using namespace render_features;
using renderer::Camera;
using renderer::SceneFrame;
using renderer::SceneFrameSetup;
using rhi::LogRhi;
using rhi::RhiLogV;

namespace
{

constexpr u32 kShotWidth = 960;
constexpr u32 kShotHeight = 540;

// The reference image is the frame reduced by 8 in each direction (box filter), so a driver's rounding differences
// vanish and the committed file stays small.
constexpr u32 kRefWidth = kShotWidth / 8;
constexpr u32 kRefHeight = kShotHeight / 8;

struct Options
{
    // Copies: the command line's strings go when it has been read.
    String<HeapAllocator> reference{HeapAllocator::Default()};        // --reference: compare the frame with this image
    String<HeapAllocator> write_reference{HeapAllocator::Default()};  // --write-reference: write the reduced frame here
    long tolerance = 40;  // thousandths of the mean channel difference that still matches
    long steps = 300;
    long threads = 1;
    long trees = 200000;
    long rocks = 400;
    long reset_every = 0;  // a device reset every N frames (0: never)
    bool cube_sky = true;
};

WorldOptions WorldFor(const Options& options)
{
    WorldOptions wo;
    wo.trees = static_cast<u32>(options.trees);
    wo.rocks = static_cast<u32>(options.rocks);
    wo.threads = static_cast<u32>(options.threads);
    return wo;
}

// The overlay: what the frame drew and what the culls did.
void OverlayText(const SceneFrame& frame, const FeaturesWorld& world, f64 frame_ms, bool cube_sky,
                 String<HeapAllocator>* greeting, String<HeapAllocator>* status)
{
    const renderer::GBufferStats& s = frame.GBufferStatistics();
    *greeting = String<HeapAllocator>(HeapAllocator::Default(), StringView("render features"));
    Array<char, 512> line;
    FormatTo(line.Data(), line.Size(),
             "%u trees, %u draws, %u instances drawn (%u tree nodes), %u chunks tested / %u skipped, %.2f ms\n",
             world.TreesPlaced(), s.draws, s.instances_visible, s.instance_tree_nodes, s.instance_chunks_tested,
             s.instance_chunks_skipped, frame_ms);
    *status = String<HeapAllocator>(HeapAllocator::Default(), StringView(line.Data()));
    const renderer::SceneShadowStats& shadows = frame.Shadows();
    if (shadows.atlas_tiles != 0)
    {
        FormatTo(line.Data(), line.Size(), "shadow tiles %u: %u drawn, %u kept, %u left out\n", shadows.atlas_tiles,
                 shadows.atlas_tiles_drawn, shadows.atlas_tiles_kept, shadows.atlas_faces_unused);
        status->Append(StringView(line.Data()));
    }
    FormatTo(line.Data(), line.Size(), "%s sky; C: switch the sky, F1: overlay, Escape: quit",
             cube_sky ? "cube map" : "procedural");
    status->Append(StringView(line.Data()));
}

// The frame reduced to kRefWidth x kRefHeight, as RGBA.
void Reduce(const byte* rgba, Vector<byte>* out)
{
    out->Resize(static_cast<usize>(kRefWidth) * kRefHeight * 4);
    for (u32 y = 0; y < kRefHeight; ++y)
    {
        for (u32 x = 0; x < kRefWidth; ++x)
        {
            u32 sum[3] = {0, 0, 0};
            for (u32 dy = 0; dy < 8; ++dy)
            {
                for (u32 dx = 0; dx < 8; ++dx)
                {
                    const byte* p = rgba + (static_cast<usize>(y * 8 + dy) * kShotWidth + x * 8 + dx) * 4;
                    sum[0] += static_cast<u32>(p[0]);
                    sum[1] += static_cast<u32>(p[1]);
                    sum[2] += static_cast<u32>(p[2]);
                }
            }
            byte* o = out->Data() + (static_cast<usize>(y) * kRefWidth + x) * 4;
            o[0] = static_cast<byte>(sum[0] / 64);
            o[1] = static_cast<byte>(sum[1] / 64);
            o[2] = static_cast<byte>(sum[2] / 64);
            o[3] = static_cast<byte>(255);
        }
    }
}

// Reads a binary PPM of exactly kRefWidth x kRefHeight; `rgb` receives the pixels.
bool ReadReference(const char* path_text, Vector<byte>* rgb)
{
    io::Path path;
    io::FilePtr in;
    Vector<u8> bytes;
    if (!io::Path::Parse(StringView(path_text), io::NativePathStyle(), &path) ||
        io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &in).Failed() ||
        !io::ReadAll(*in, &bytes, 1 << 20).Ok())
    {
        return false;
    }
    Array<char, 32> header;
    FormatTo(header.Data(), header.Size(), "P6\n%u %u\n255\n", kRefWidth, kRefHeight);
    const usize header_size = CStrLength(header.Data());
    const usize pixels = static_cast<usize>(kRefWidth) * kRefHeight * 3;
    if (bytes.Size() != header_size + pixels || MemCompare(bytes.Data(), header.Data(), header_size) != 0)
    {
        return false;
    }
    rgb->Resize(pixels);
    MemCopy(rgb->Data(), bytes.Data() + header_size, pixels);
    return true;
}

// Writes the reduced frame and/or compares it with the reference; false when it differs by more than the tolerance.
bool CheckReference(const Options& options, const byte* rgba)
{
    Vector<byte> reduced;
    Reduce(rgba, &reduced);
    io::Path file;
    if (options.write_reference.Length() != 0 &&
        (!io::Path::Parse(options.write_reference.View(), io::NativePathStyle(), &file) ||
         !demo::WritePpm(file, kRefWidth, kRefHeight, reduced.Data()).Ok()))
    {
        RhiLogV(LogVerbosity::Error, "render_features_demo: could not write %s", options.write_reference.CStr());
        return false;
    }
    if (options.reference.Length() == 0)
    {
        return true;
    }
    Vector<byte> expected;
    if (!ReadReference(options.reference.CStr(), &expected))
    {
        RhiLogV(LogVerbosity::Error, "render_features_demo: %s is not a %ux%u binary PPM", options.reference.CStr(),
                kRefWidth, kRefHeight);
        return false;
    }
    u64 total = 0;
    for (usize i = 0; i < static_cast<usize>(kRefWidth) * kRefHeight; ++i)
    {
        for (usize c = 0; c < 3; ++c)
        {
            const int a = static_cast<int>(reduced[i * 4 + c]);
            const int b = static_cast<int>(expected[i * 3 + c]);
            total += static_cast<u64>(a > b ? a - b : b - a);
        }
    }
    const f64 mean = static_cast<f64>(total) / (static_cast<f64>(kRefWidth) * kRefHeight * 3.0 * 255.0);
    const bool match = mean * 1000.0 <= static_cast<f64>(options.tolerance);
    RhiLogV(match ? LogVerbosity::Info : LogVerbosity::Error,
            "render_features_demo: the frame %s the reference (mean difference %.4f, tolerance %.4f)",
            match ? "matches" : "differs from", mean, static_cast<f64>(options.tolerance) / 1000.0);
    return match;
}

bool ParseCount(StringView text, long min, long max, long* out)
{
    char* end = nullptr;
    const long value = CStrToLong(text.Data(), &end, 10);
    if (end == text.Data() || *end != '\0' || value < min || value > max)
    {
        return false;
    }
    *out = value;
    return true;
}

const char kUsage[] =
    "usage: render_features_demo [--frames N] [--screenshot out.ppm] [--sky procedural|cube]\n"
    "          [--backend wayland|x11|win32|cocoa] [--trees N] [--rocks N] [--threads N] [--reset-every N]\n"
    "       render_features_demo --headless [--steps N] [--threads N] [--trees N] [--rocks N]\n"
    "  --frames N       stop after N frames (--screenshot: 240)\n"
    "  --screenshot P   draw offscreen, no window, and write the last frame to P (a binary PPM)\n"
    "  --reference P    compare the frame, reduced 8 times, with the image P (--tolerance N thousandths, default 40)\n"
    "  --write-reference P  write that reduced image to P\n"
    "  --sky S          the cube map sky (default) or the procedural gradient\n"
    "  --trees N        trees to place (default 200000)\n"
    "  --rocks N        rocks to place (default 400)\n"
    "  --threads N      threads of the job scheduler (headless and offscreen; default 1)\n"
    "  --reset-every N  reset the graphics device every N frames\n"
    "  --headless       no window and no device: step the physics, print the hash of its state and of the visible\n"
    "                   instance list of the last frame (--steps N, default 300)\n"
    "  --backend B      display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "Keys: C switches the sky, F1 hides the overlay, Escape quits.\n";

const os::CommandLineOption kOptions[] = {
    {"reference", true}, {"write-reference", true}, {"tolerance", true}, {"sky", true},         {"trees", true},
    {"rocks", true},     {"threads", true},         {"steps", true},     {"reset-every", true},
};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "render_features_demo";
    desc.usage = kUsage;
    desc.options = vse::Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0]));
    desc.fixed_tick_rate = true;  // the world steps kStepSeconds
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = kShotWidth;
    desc.screenshot_height = kShotHeight;
    desc.screenshot_frames = 240;
    return desc;
}

class FeaturesDemo final : public app::Application
{
public:
    FeaturesDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    jobs::Scheduler::Config OnSchedulerConfig() override;
    void OnSceneSetup(SceneFrameSetup& setup) override;
    bool OnStart() override;
    void OnDeviceReset(rhi::Device* device) override { gpu_.Rebind(device); }  // also null
    void OnInput(const app::Input& input) override;
    void OnTick(const loop::TickInfo&, const app::Input&) override { world_.Step(); }
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(vse::Span<const byte> rgba, u32 width, u32 height) override;
    void OnShutdown() override;

private:
    // Headless: there is no window or picture, only the steps.
    bool StepsOnly() const { return Headless() && !Screenshot(); }
    void ReportHeadless();

    Options options_;
    FeaturesWorld world_;  // outlives the device side that mirrors it
    FeaturesGpu gpu_;
    f64 frame_ms_ = 0.0;
    f64 seconds_ = 0.0;  // since the window opened
    f32 delta_ = 0.0f;
    long frames_ = 0;
    bool overlay_on_ = true;
    bool cube_sky_ = true;
    bool started_ = false;
};

bool FeaturesDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("render_features_demo: no arguments are taken\n");
        return false;
    }
    StringView value;
    if ((line.TryGetOption("steps", value) && !ParseCount(value, 1, 1000000, &options_.steps)) ||
        (line.TryGetOption("threads", value) && !ParseCount(value, 1, 64, &options_.threads)) ||
        (line.TryGetOption("trees", value) && !ParseCount(value, 0, 1000000, &options_.trees)) ||
        (line.TryGetOption("rocks", value) && !ParseCount(value, 0, 100000, &options_.rocks)) ||
        (line.TryGetOption("tolerance", value) && !ParseCount(value, 0, 1000, &options_.tolerance)) ||
        (line.TryGetOption("reset-every", value) && !ParseCount(value, 1, 10000000, &options_.reset_every)))
    {
        out::PrintError("render_features_demo: a number is out of range\n");
        return false;
    }
    if (options_.reset_every > 0 && Headless())
    {
        out::PrintError("render_features_demo: --reset-every needs a window\n");
        return false;
    }
    if (line.TryGetOption("sky", value))
    {
        if (value != StringView("cube") && value != StringView("procedural"))
        {
            out::PrintError("render_features_demo: --sky is procedural or cube\n");
            return false;
        }
        options_.cube_sky = value == StringView("cube");
    }
    if (line.TryGetOption("reference", value))
    {
        options_.reference = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if (line.TryGetOption("write-reference", value))
    {
        options_.write_reference = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    cube_sky_ = options_.cube_sky;
    if (StepsOnly())
    {
        SetFrames(static_cast<u64>(options_.steps));
    }
    return true;
}

jobs::Scheduler::Config FeaturesDemo::OnSchedulerConfig()
{
    jobs::Scheduler::Config config;
    config.pin = false;
    if (Headless())
    {
        config.participants = static_cast<u32>(options_.threads);
    }
    return config;
}

void FeaturesDemo::OnSceneSetup(SceneFrameSetup& setup)
{
    setup.max_objects = 1024;
    setup.max_lights = 8;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
}

bool FeaturesDemo::OnStart()
{
    if (!world_.Build(WorldFor(options_), &Jobs()))
    {
        out::PrintError("render_features_demo: %s\n", world_.Error());
        return false;
    }
    started_ = true;
    if (StepsOnly())
    {
        return true;
    }
    GpuOptions go;
    go.resources = &Gpu().Resources();
    go.cube_sky = options_.cube_sky;
    SceneFrame& frame = *Gpu().Scene();
    if (!gpu_.Create(Gpu().Device(), frame.Materials(), frame.Templates(), &world_, go))
    {
        RhiLogV(LogVerbosity::Error, "render_features_demo: %s", gpu_.Error());
        return false;
    }
    frame.SetSky(gpu_.Sky(), 1.0f);
    if (Window() != nullptr)
    {
        frame.SetOverlayScale(Window()->ContentScale());
    }
    return true;
}

void FeaturesDemo::OnInput(const app::Input& input)
{
    if (Window() == nullptr)
    {
        return;
    }
    if (input.edges.Pressed(os::Key::F1))
    {
        overlay_on_ = !overlay_on_;
    }
    if (input.edges.Pressed(os::Key::C))
    {
        cube_sky_ = !cube_sky_;
        gpu_.SetCubeSky(cube_sky_);
        Gpu().Scene()->SetSky(gpu_.Sky(), 1.0f);
    }
    if (input.edges.Pressed(os::Key::Escape))
    {
        Quit(0);
    }
}

void FeaturesDemo::OnFrame(f64 seconds)
{
    const f64 dt = seconds < 0.1 ? seconds : 0.1;
    delta_ = static_cast<f32>(dt);
    seconds_ += dt;
    frame_ms_ = frame_ms_ * 0.9 + dt * 1000.0 * 0.1;
}

void FeaturesDemo::OnRender(f32)
{
    gpu_.Sync();
    SceneFrame& frame = *Gpu().Scene();
    String<HeapAllocator> greeting(HeapAllocator::Default());
    String<HeapAllocator> text(HeapAllocator::Default());
    OverlayText(frame, world_, Screenshot() ? 0.0 : frame_ms_, cube_sky_, &greeting, &text);
    frame.SetOverlay(overlay_on_, greeting.View(), text.View());
    const Camera view = world_.ChaseCamera(Gpu().AspectRatio());
    if (Screenshot())
    {
        // The simulation's time, so the picture is the same each run.
        const u32 steps = world_.StepCount();
        DrawAt(gpu_.Scene(), view, static_cast<f32>(steps > 0 ? steps - 1 : 0) * kStepSeconds, kStepSeconds);
        return;
    }
    if (DrawAt(gpu_.Scene(), view, static_cast<f32>(seconds_), delta_) == renderer::FrameStatus::Failed || Quitting())
    {
        return;
    }
    ++frames_;
    if (options_.reset_every > 0 && frames_ % options_.reset_every == 0)
    {
        frame.GetRenderer()->ForceDeviceReset();
    }
}

bool FeaturesDemo::OnScreenshot(vse::Span<const byte> rgba, u32, u32)
{
    if (!CheckReference(options_, rgba.Data()))
    {
        return false;
    }
    const renderer::GBufferStats& s = Gpu().Scene()->GBufferStatistics();
    RhiLogV(LogVerbosity::Info,
            "render_features_demo: wrote %s (%u trees, %u draws, %u instances drawn, %u tree nodes)", ScreenshotPath(),
            world_.TreesPlaced(), s.draws, s.instances_visible, s.instance_tree_nodes);
    return true;
}

void FeaturesDemo::ReportHeadless()
{
    bool valid = false;
    const u64 physics_hash = world_.PhysicsHash(&valid);
    const VisibleSummary visible = world_.Visible(world_.ChaseCamera(16.0f / 9.0f), &Jobs());
    const Vec3 at = world_.CharacterPosition();
    const bool on_ground = at.y > world_.HeightAt(at.x, at.z) - 0.1f;
    const bool ok = valid && on_ground && visible.tree.nodes_emitted > 0;
    out::Print("render_features_demo: %ld steps, %ld threads, %u trees, state hash 0x%016llx, visible hash 0x%016llx, "
               "%u tree nodes and %u rock runs visible %s\n",
               options_.steps, options_.threads, world_.TreesPlaced(), static_cast<unsigned long long>(physics_hash),
               static_cast<unsigned long long>(visible.hash), visible.tree.nodes_emitted, visible.rocks.runs,
               ok ? "ok" : "FAILED");
    if (!ok)
    {
        Fail();
    }
}

void FeaturesDemo::OnShutdown()
{
    if (StepsOnly())
    {
        if (started_ && ExitCode() == 0)
        {
            ReportHeadless();
        }
        return;
    }
    if (Window() != nullptr && ExitCode() == 0)
    {
        RhiLogV(LogVerbosity::Info, "render_features_demo: showed the scene for %ld frames (%u trees)", frames_,
                world_.TreesPlaced());
    }
    Gpu().WaitIdle();
    gpu_.Destroy();
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);
    FeaturesDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
