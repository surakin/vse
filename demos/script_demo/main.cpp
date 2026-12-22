// script_demo: a game written in Lua that uses every core (Phase 27 Day 475). A crowd of bodies wander, flock and flee,
// a player walks a square (the arrows or W, A, S, D take it over), pickups chime when it walks in, and a planner
// searches a field with `task.parallel_for`. In a window with an overlay (the script time, the speedup over one thread,
// the partitions' load and, on request, the hottest functions), offscreen with --screenshot, or headless with
// --headless, which prints the state hash: the same whatever --threads says. The script is the build's minted blob;
// edit its copy in the dev directory and the running game reloads it. See README.md.

#include "app/application.h"
#include "asset/cpu_loaders.h"
#include "asset/resource_manager.h"
#include "audio/audio_settings.h"
#include "audio/audio_system.h"
#include "containers/array.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "cstr/number.h"
#include "demo_view.h"
#include "demo_world.h"
#include "io/file_system.h"
#include "jobs/scheduler.h"
#include "log/output.h"
#include "os/os.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "renderer/render_settings.h"
#include "rhi/rhi_log.h"
#include "script/script_settings.h"
#include "string/string.h"
#include "build_paths.h"

using namespace vse;
// Using-declarations, not `using namespace rhi`: this file is merged with the world's in a unity build, where a
// namespace directive would make names such as `Span` ambiguous there.
using renderer::Camera;
using rhi::LogRhi;
using rhi::RhiLogV;

namespace
{

constexpr f32 kStep = 1.0f / 60.0f;
constexpr u64 kHeadlessFrames = 600;

struct Options
{
    long threads = 0;
    long partitions = 16;
    long entities = 2000;
    long report = 100;
    bool built_in = false;  // the built-in copy of the script instead of the minted blob
    bool null_audio = false;
};

void RegisterProgramSettings(::vse::settings::Registry* registry, void*)
{
    script::RegisterScriptSettings(registry);
    audio::RegisterAudioSettings(registry);
}

// The build's minted script, mounted at "/".
struct MintedScripts
{
    asset::TypeRegistry types;
    UniquePtr<asset::ResourceManager> manager;

    bool Open()
    {
        asset::ManagerConfig config;
        config.buffer_pool_bytes = u64{4} << 20;
        manager = MakeUnique<asset::ResourceManager>(types, config);
        asset::RegisterCpuLoaders(manager.Get());
        io::Path dir;
        if (!io::Path::Parse(StringView(vse::build_paths::SCRIPT_DEMO_MINTED_DIR), io::NativePathStyle(), &dir) ||
            !manager->MountPath(StringView("/"), dir, 0).Ok())
        {
            out::PrintError("script_demo: the minted script directory %s cannot be mounted (build the target "
                            "script_demo_minted, or run with --built-in)\n",
                            vse::build_paths::SCRIPT_DEMO_MINTED_DIR);
            return false;
        }
        return true;
    }
};

// What the overlay shows, measured as the game runs.
class Overlay
{
public:
    void SetThreads(usize threads) { threads_ = threads; }

    // After each frame: the script time at the thread count it ran with, and the partitions' load.
    void Measure(script_demo::DemoWorld& world, bool one_thread)
    {
        const f64 ms = world.LastScriptSeconds() * 1000.0;
        f64& average = one_thread ? one_ms_ : many_ms_;
        average = average <= 0.0 ? ms : average * 0.9 + ms * 0.1;
        const f64 physics = world.LastPhysicsSeconds() * 1000.0;
        physics_ms_ = physics_ms_ <= 0.0 ? physics : physics_ms_ * 0.9 + physics * 0.1;
        world.Runtime().LastPartitionLoad(&load_);
        ++frames_;
        if (profiling_ && frames_ % 30 == 0)
        {
            hot_.Clear();
            world.Runtime().ProfileReport(&hot_, 3);
        }
    }

    void SetProfiling(script_demo::DemoWorld& world, bool on)
    {
        profiling_ = on;
        world.Runtime().SetProfiling(on);
        hot_.Clear();
    }
    bool Profiling() const { return profiling_; }

    void Text(const script_demo::DemoWorld& world, bool one_thread, String<HeapAllocator>* greeting,
              String<HeapAllocator>* status) const
    {
        Array<char, 160> line;
        FormatTo(line.Data(), line.Size(), "script_demo: %u Lua bodies on %zu thread%s", world.EntityCount(),
                 static_cast<size_t>(one_thread ? 1 : threads_), one_thread || threads_ == 1 ? "" : "s");
        *greeting = String<HeapAllocator>(HeapAllocator::Default(), StringView(line.Data()));
        status->Clear();
        const f64 now_ms = one_thread ? one_ms_ : many_ms_;
        if (one_ms_ > 0.0 && many_ms_ > 0.0)
        {
            FormatTo(line.Data(), line.Size(),
                     "scripts %.1f ms a frame; 1 thread %.1f ms, %zu threads %.1f ms: %.1fx\n", now_ms, one_ms_,
                     static_cast<size_t>(threads_), many_ms_, one_ms_ / many_ms_);
        }
        else
        {
            FormatTo(line.Data(), line.Size(), "scripts %.1f ms a frame (T: one thread, to compare)\n", now_ms);
        }
        status->Append(StringView(line.Data()));
        u64 busiest = 0;
        u64 sum = 0;
        u32 busy = 0;
        for (const script::PartitionLoad& l : load_)
        {
            busiest = l.nanoseconds > busiest ? l.nanoseconds : busiest;
            sum += l.nanoseconds;
            busy += l.instances != 0 ? 1u : 0u;
        }
        FormatTo(line.Data(), line.Size(),
                 "last frame: %u of %zu partitions busy, the busiest %.2f ms, mean %.2f ms; physics %.1f ms\n", busy,
                 static_cast<size_t>(load_.Size()), static_cast<f64>(busiest) * 1e-6,
                 busy != 0 ? static_cast<f64>(sum) * 1e-6 / static_cast<f64>(busy) : 0.0, physics_ms_);
        status->Append(StringView(line.Data()));
        FormatTo(line.Data(), line.Size(), "pickups %llu, script reloads %llu, errors %llu\n",
                 static_cast<unsigned long long>(world.PickupsCollected()),
                 static_cast<unsigned long long>(world.FileReloads()),
                 static_cast<unsigned long long>(world.ScriptStats().errors));
        status->Append(StringView(line.Data()));
        if (profiling_)
        {
            status->Append(StringView("hot:"));
            for (const script::ProfileEntry& e : hot_)
            {
                FormatTo(line.Data(), line.Size(), " %s:%u %.2f ms", e.name.CStr(), e.line,
                         static_cast<f64>(e.nanoseconds) * 1e-6 / 30.0);
                status->Append(StringView(line.Data()));
            }
            status->Append(StringView("\n"));
        }
        status->Append(StringView("arrows/WASD move, Q/E turn, T one thread, P profile, F1 overlay"));
    }

private:
    usize threads_ = 1;
    f64 one_ms_ = 0.0;
    f64 many_ms_ = 0.0;
    f64 physics_ms_ = 0.0;
    u64 frames_ = 0;
    bool profiling_ = false;
    Vector<script::PartitionLoad> load_;
    Vector<script::ProfileEntry> hot_;
};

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
    "usage: script_demo [--threads N] [--partitions P] [--entities N] [--headless [--frames N] [--report N]]\n"
    "          [--screenshot out.ppm] [--backend wayland|x11|win32|cocoa] [--audio platform|null] [--built-in]\n"
    "  --threads N      worker threads (default: the machine's); T in the window runs the scripts on one\n"
    "  --partitions P   script partitions (default 16)\n"
    "  --entities N     bodies with a behavior (default 2000)\n"
    "  --report N       --headless: print the state hash every N frames (default 100; --frames N, default 600)\n"
    "  --screenshot P   run N frames (--frames N, default 240) offscreen and write the last picture to P (a binary PPM)\n"
    "  --backend B      display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "  --audio A        the sound device: platform (default; the null device when it cannot open) or null\n"
    "  --built-in       run the built-in copy of the script instead of the build's minted blob\n"
    "Hot reload: --script-dev-directory DIR (the setting script.dev_directory; default: the build's dev directory)\n"
    "is watched for the script's .lua file.\n"
    "Keys: arrows or W/A/S/D move the player, Q/E turn the camera, T one thread, P profile, F1 overlay.\n";

const os::CommandLineOption kOptions[] = {{"threads", true}, {"partitions", true}, {"entities", true},
                                          {"report", true},  {"audio", true},      {"built-in", false}};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "script_demo";
    desc.usage = kUsage;
    desc.options = Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0]));
    desc.register_settings = &RegisterProgramSettings;
    desc.fixed_tick_rate = true;  // the world steps 1/60 s
    desc.drawing = app::DrawingLevel::Scene;
    desc.max_ticks_per_frame = 1;  // a heavy tick: one a frame, and the game slows rather than the picture
    desc.screenshot_width = 960;
    desc.screenshot_height = 540;
    desc.screenshot_frames = 240;
    return desc;
}

class ScriptDemo final : public app::Application
{
public:
    ScriptDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    jobs::Scheduler::Config OnSchedulerConfig() override;
    void OnSceneSetup(renderer::SceneFrameSetup& setup) override;
    bool OnStart() override;
    void OnDeviceReset(rhi::Device* device) override { view_.Rebind(device); }
    void OnInput(const app::Input& input) override;
    void OnTick(const loop::TickInfo& tick, const app::Input& input) override;
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(Span<const byte> rgba, u32 width, u32 height) override;
    void OnShutdown() override;

private:
    bool StepsOnly() const { return Headless() && !Screenshot(); }
    // Makes the sound (in a window) and the world, once; false when the script cannot be had.
    bool EnsureWorld();

    Options options_;
    // In this order: the world uses the sound's mixer and the minted script's manager.
    MintedScripts minted_;
    audio::AudioSystem sound_;
    UniquePtr<script_demo::DemoWorld> world_;
    script_demo::DemoView view_;
    Overlay overlay_;
    f32 angle_ = 0.6f;
    u64 frames_ = 0;
    bool tried_ = false;
    bool sound_on_ = false;
    bool one_thread_ = false;
    bool overlay_on_ = true;
    bool started_ = false;
};

bool ScriptDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("script_demo: unexpected argument\n");
        return false;
    }
    options_.threads = static_cast<long>(jobs::DefaultParticipantCount());
    StringView value;
    if ((line.TryGetOption("threads", value) && !ParseCount(value, 1, 256, &options_.threads)) ||
        (line.TryGetOption("partitions", value) && !ParseCount(value, 1, 1024, &options_.partitions)) ||
        (line.TryGetOption("entities", value) && !ParseCount(value, 1, 200000, &options_.entities)) ||
        (line.TryGetOption("report", value) && !ParseCount(value, 1, 10000000, &options_.report)))
    {
        out::PrintError("script_demo: a number is out of range\n");
        return false;
    }
    options_.built_in = line.HasFlag("built-in");
    if (line.TryGetOption("audio", value))
    {
        if (value != StringView("platform") && value != StringView("null"))
        {
            out::PrintError("script_demo: --audio is platform or null\n");
            return false;
        }
        options_.null_audio = value == StringView("null");
    }
    if (StepsOnly() && Frames() == 0)
    {
        SetFrames(kHeadlessFrames);
    }
    return true;
}

jobs::Scheduler::Config ScriptDemo::OnSchedulerConfig()
{
    jobs::Scheduler::Config config;
    config.participants = static_cast<usize>(options_.threads);
    config.pin = false;
    return config;
}

bool ScriptDemo::EnsureWorld()
{
    if (tried_)
    {
        return world_ != nullptr && world_->Ok();
    }
    tried_ = true;
    if (!options_.built_in && !minted_.Open())
    {
        return false;
    }
    script_demo::DemoOptions demo;
    demo.entities = static_cast<u32>(options_.entities);
    demo.partitions = static_cast<u32>(options_.partitions);
    demo.minted = options_.built_in ? nullptr : minted_.manager.Get();
    if (Window() != nullptr)
    {
        // The sound: the platform's device, or the null one when it cannot open or --audio null asks.
        audio::AudioSystemConfig sound_config;
        sound_config.settings = audio::AudioSettingsFromRegistry(Settings().GetRegistry());
        sound_config.kind = options_.null_audio ? audio::DeviceKind::Null : audio::DeviceKind::Platform;
        sound_.Init(sound_config, os::MonotonicTimeNanos());
        sound_on_ = true;
        demo.input = true;
        demo.mixer = &sound_.GetMixer();
        demo.sample_rate = sound_.GetMixer().Config().sample_rate;
    }
    world_ = MakeUnique<script_demo::DemoWorld>(demo);
    overlay_.SetThreads(Jobs().ParticipantCount());
    return world_->Ok();
}

void ScriptDemo::OnSceneSetup(renderer::SceneFrameSetup& setup)
{
    if (EnsureWorld())  // the frame's room depends on how many bodies the world has
    {
        setup.max_objects = static_cast<u32>(world_->VisualCount()) + 8;
    }
    setup.max_lights = 4;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
}

bool ScriptDemo::OnStart()
{
    if (!EnsureWorld())
    {
        return false;
    }
    if (StepsOnly())
    {
        out::Print("script_demo: %u bodies, %ld partitions, %zu threads, the %s script\n", world_->EntityCount(),
                   options_.partitions, static_cast<size_t>(Jobs().ParticipantCount()),
                   options_.built_in ? "built-in" : "minted");
        started_ = true;
        return true;
    }
    if (!view_.Create(Gpu().Device(), Gpu().Scene()->Materials(), Gpu().Scene()->Templates(), &Gpu().Resources(),
                      *world_))
    {
        RhiLogV(LogVerbosity::Error, "script_demo: could not create the view");
        return false;
    }
    if (Window() != nullptr)
    {
        String<HeapAllocator> directory = script::ScriptDevDirectory(Settings().GetRegistry());
        if (directory.Length() == 0)
        {
            directory = String<HeapAllocator>(HeapAllocator::Default(),
                                              StringView(vse::build_paths::SCRIPT_DEMO_DEV_DIR));
        }
        if (world_->WatchDirectory(directory.View()))
        {
            RhiLogV(LogVerbosity::Info, "script_demo: edit %s/%s.lua and the game reloads it", directory.CStr(),
                    script_demo::kDemoScriptKey);
        }
        else
        {
            RhiLogV(LogVerbosity::Warn, "script_demo: %s cannot be watched; no hot reload", directory.CStr());
        }
        Gpu().Scene()->SetOverlayScale(Window()->ContentScale());
        RhiLogV(LogVerbosity::Info,
                "script_demo keys: arrows or W/A/S/D move the player, Q/E turn the camera, T runs the scripts on one "
                "thread (again: on all), P shows the hottest functions, F1 the overlay");
    }
    started_ = true;
    return true;
}

void ScriptDemo::OnInput(const app::Input& input)
{
    if (input.edges.Pressed(os::Key::T))
    {
        one_thread_ = !one_thread_;
    }
    if (input.edges.Pressed(os::Key::P) && world_ != nullptr)
    {
        overlay_.SetProfiling(*world_, !overlay_.Profiling());
    }
    if (input.edges.Pressed(os::Key::F1))
    {
        overlay_on_ = !overlay_on_;
    }
}

void ScriptDemo::OnTick(const loop::TickInfo&, const app::Input& input)
{
    script_demo::DemoWorld& world = *world_;
    world.Frame(one_thread_ ? nullptr : &Jobs(), Window() != nullptr ? &input.state : nullptr);
    overlay_.Measure(world, one_thread_);
    const u64 frame = world.Frames();
    if (StepsOnly() && (frame % static_cast<u64>(options_.report) == 0 || frame == Frames()))
    {
        out::Print("frame %llu: scripts %.2f ms, physics %.2f ms, pickups %llu, errors %llu, hash %016llx\n",
                   static_cast<unsigned long long>(frame), world.LastScriptSeconds() * 1000.0,
                   world.LastPhysicsSeconds() * 1000.0, static_cast<unsigned long long>(world.PickupsCollected()),
                   static_cast<unsigned long long>(world.ScriptStats().errors),
                   static_cast<unsigned long long>(world.StateHash()));
    }
}

void ScriptDemo::OnFrame(f64 seconds)
{
    if (Window() == nullptr)
    {
        return;
    }
    const f32 dt = static_cast<f32>(seconds < 0.1 ? seconds : 0.1);
    angle_ += InputNow().keyboard.IsDown(os::Key::E) ? dt : 0.0f;
    angle_ -= InputNow().keyboard.IsDown(os::Key::Q) ? dt : 0.0f;
    world_->PollReload();
    sound_.Update(os::MonotonicTimeNanos());
    if (++frames_ % 300 == 0)
    {
        RhiLogV(LogVerbosity::Info, "script_demo: frame %llu, scripts %.2f ms, pickups %llu, hash %016llx",
                static_cast<unsigned long long>(frames_), world_->LastScriptSeconds() * 1000.0,
                static_cast<unsigned long long>(world_->PickupsCollected()),
                static_cast<unsigned long long>(world_->StateHash()));
    }
}

void ScriptDemo::OnRender(f32)
{
    view_.Sync(*world_);
    String<HeapAllocator> greeting(HeapAllocator::Default());
    String<HeapAllocator> text(HeapAllocator::Default());
    overlay_.Text(*world_, one_thread_, &greeting, &text);
    Gpu().Scene()->SetOverlay(overlay_on_, greeting.View(), text.View());
    if (Screenshot() && world_->Frames() > 0)
    {
        angle_ = 0.6f + 0.1f * static_cast<f32>(world_->Frames() - 1) * kStep;
    }
    Draw(view_.Scene(), view_.CameraAt(angle_, Gpu().AspectRatio()));
}

bool ScriptDemo::OnScreenshot(Span<const byte>, u32, u32)
{
    const script_demo::DemoWorld& world = *world_;
    if (world.ScriptStats().errors != 0)
    {
        return false;  // said at shutdown
    }
    RhiLogV(LogVerbosity::Info,
            "script_demo: wrote %s (%u bodies, %u objects drawn, %llu frames, %llu script reloads, hash %016llx)",
            ScreenshotPath(), world.EntityCount(), view_.ObjectCount(), static_cast<unsigned long long>(world.Frames()),
            static_cast<unsigned long long>(world.FileReloads()), static_cast<unsigned long long>(world.StateHash()));
    return true;
}

void ScriptDemo::OnShutdown()
{
    if (started_ && world_->ScriptStats().errors != 0)
    {
        RhiLogV(LogVerbosity::Error, "script_demo: the scripts reported %llu errors",
                static_cast<unsigned long long>(world_->ScriptStats().errors));
        Fail();
    }
    else if (started_ && Window() != nullptr && ExitCode() == 0)
    {
        RhiLogV(LogVerbosity::Info, "script_demo: ran %llu frames in a window, %llu pickups, hash %016llx",
                static_cast<unsigned long long>(frames_), static_cast<unsigned long long>(world_->PickupsCollected()),
                static_cast<unsigned long long>(world_->StateHash()));
    }
    if (sound_on_)
    {
        sound_.Shutdown();
    }
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);
    ScriptDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
