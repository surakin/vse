#include "cstr/cstr.h"
#include "app/application.h"

#include "cstr/format.h"
#include "cstr/number.h"
#include "debug/program_setup.h"
#include "log/assert.h"
#include "log/output.h"
#include "platform/input_event.h"
#include "rhi/backends/backends.h"

namespace vse::app
{

namespace
{

constexpr u64 kNanosPerSecond = 1000000000;

struct SettingsContext
{
    const ApplicationDesc* desc;
    InputActions* actions;
};

void RegisterAppSettings(settings::Registry* registry, void* user)
{
    const ApplicationDesc& desc = *static_cast<const SettingsContext*>(user)->desc;
    settings::SettingDesc rate = settings::MakeInt("app.tick_rate", desc.tick_rate, 1, 1000);
    rate.flag = "tick-rate";
    rate.env = "ENGINE_APP_TICK_RATE";
    rate.description = "simulation ticks a second";
    rate.group = "app";
    rate.flags = settings::kRestartRequired;
    registry->Register(rate);
    settings::SettingDesc ticks = settings::MakeInt("app.max_ticks_per_frame", desc.max_ticks_per_frame, 1, 1000);
    ticks.description = "the most ticks one frame runs; time beyond it is dropped";
    ticks.group = "app";
    ticks.flags = settings::kRestartRequired | settings::kAdvanced;
    registry->Register(ticks);
    settings::SettingDesc cap = settings::MakeInt("app.frame_cap", 0, 0, 10000);
    cap.env = "ENGINE_APP_FRAME_CAP";
    cap.description = "the most frames a second (0: no cap; a window with no device runs at the tick rate)";
    cap.group = "app";
    cap.flags = settings::kRestartRequired;
    registry->Register(cap);
    if (desc.register_settings != nullptr)
    {
        desc.register_settings(registry, desc.register_user);
    }
    static_cast<const SettingsContext*>(user)->actions->Register(registry);
}

bool ParseCount(StringView text, u64* out)
{
    u64 value = 0;
    for (usize i = 0; i < text.Length(); ++i)
    {
        const char c = text[i];
        if (c < '0' || c > '9' || value > 100000000000ull)
        {
            return false;
        }
        value = value * 10 + static_cast<u64>(c - '0');
    }
    *out = value;
    return text.Length() > 0;
}

}  // namespace

Application::Application(const ApplicationDesc& desc) : loop::MainLoop(loop::LoopConfig()), desc_(desc) {}

jobs::Scheduler& Application::Jobs()
{
    if (jobs_ == nullptr)
    {
        jobs_ = MakeUnique<jobs::Scheduler>(OnSchedulerConfig());
    }
    return *jobs_;
}

bool Application::ParseArguments(int argc, char** argv, i32* exit_code)
{
    *exit_code = kExitUsage;
    String<HeapAllocator> usage(HeapAllocator::Default(), StringView(desc_.usage));
    // A program that describes one of these itself, saying more about it, is not repeated.
    if (CStrFind(desc_.usage, "\n  --frames ") == nullptr)
    {
        usage.Append("  --frames N      stop after N frames\n");
    }
    if (desc_.headless_option && CStrFind(desc_.usage, "\n  --headless ") == nullptr)
    {
        usage.Append("  --headless      run without a window\n");
    }
    OnActions(actions_);
    SettingsContext context{&desc_, &actions_};
    if (!settings_.Begin(desc_.name, usage.CStr(), argc, argv, &RegisterAppSettings, &context))
    {
        return false;
    }
    actions_.Read(settings_.Get());
    Vector<os::CommandLineOption> options;
    options.Push({"frames", true});
    if (desc_.headless_option)
    {
        options.Push({"headless", false});
    }
    options.Push(debug::kCrashHandlerOption);
    options.Push(debug::kCrashTestOption);
    if (desc_.drawing != DrawingLevel::None)
    {
        options.Push({"screenshot", true});
    }
    for (usize i = 0; i < desc_.options.Size(); ++i)
    {
        options.Push(desc_.options[i]);
    }
    const os::CommandLine<HeapAllocator> line(HeapAllocator::Default(), settings_.RestCount(), settings_.RestArgs(),
                                              Span<const os::CommandLineOption>(options.Data(), options.Size()));
    if (settings_.Get().CommandLine().help)
    {
        *exit_code = settings_.Finish();  // before the program reads arguments it may require
        return false;
    }
    if (!line.Ok())
    {
        out::PrintError("%s: %s\n", desc_.name, line.Error().Data());
        return false;
    }
    StringView value;
    if (line.TryGetOption("frames", value) && !ParseCount(value, &frames_wanted_))
    {
        out::PrintError("%s: --frames takes a count\n", desc_.name);
        return false;
    }
    headless_ = !desc_.window || (desc_.headless_option && line.HasFlag("headless"));
    if (line.TryGetOption("screenshot", value))
    {
        if (value.Empty())
        {
            out::PrintError("%s: --screenshot takes a file\n", desc_.name);
            return false;
        }
        screenshot_ = String<HeapAllocator>(HeapAllocator::Default(), value);
        headless_ = true;  // one picture, drawn to a texture
        if (frames_wanted_ == 0)
        {
            frames_wanted_ = desc_.screenshot_frames;
        }
    }
    if (!OnCommandLine(line))
    {
        return false;
    }
    const int code = settings_.Finish();
    if (code >= 0)
    {
        *exit_code = code;
        return false;
    }
    return !OnCommandOnly(exit_code);
}

bool Application::OpenWindow()
{
    const ProgramSettings::Effective effective = settings_.ReadEffective();
    if (!window_host_.Open(os::ParseWindowBackend(StringView(effective.window_backend)),
                           title_.Length() != 0 ? title_.CStr() : desc_.name, desc_.width, desc_.height,
                           &window_input_))
    {
        out::PrintError("%s: could not open a window\n", desc_.name);
        return false;
    }
    window_ = window_host_.Get();
    return true;
}

i32 Application::Main(int argc, char** argv)
{
    rhi::RegisterCompiledBackends();
    const debug::ProgramDebugSetup debug_setup = debug::StartProgramDebugging(argc, argv);
    debug::RunCrashTest(debug_setup.crash_test);
    i32 exit_code = 0;
    if (!ParseArguments(argc, argv, &exit_code))
    {
        return exit_code;
    }
    const SharedPtr<const settings::SettingsSnapshot> snapshot = settings_.Get().Snapshot();
    const auto read = [&](const char* key)
    { return static_cast<u64>(snapshot->Get(settings_.GetRegistry().Find(StringView(key))).AsInt()); };
    loop::LoopConfig config;
    config.clock.tick_rate = static_cast<u32>(read("app.tick_rate"));
    if (desc_.fixed_tick_rate && config.clock.tick_rate != desc_.tick_rate)
    {
        out::PrintError("%s: the simulation steps %u times a second; app.tick_rate cannot be changed\n", desc_.name,
                        desc_.tick_rate);
        return kExitUsage;
    }
    config.clock.max_ticks_per_frame = static_cast<u32>(read("app.max_ticks_per_frame"));
    const u64 cap = read("app.frame_cap");
    config.frame_cap_nanos = cap != 0 ? kNanosPerSecond / cap : 0;
    loop::TimeSource* time = desc_.time;
    if (headless_ && time == nullptr)
    {
        // Nothing paces a program without a window: counted frames run on a clock of their own, a tick each, and an
        // open-ended run sleeps out each tick.
        const u64 tick = kNanosPerSecond / config.clock.tick_rate;
        if (frames_wanted_ != 0)
        {
            counts_ticks_ = true;
            time = &virtual_time_;
            config.frame_cap_nanos = tick + 1;  // no shorter than any tick, so each frame after the first has one due
        }
        else if (config.frame_cap_nanos == 0)
        {
            config.frame_cap_nanos = tick;
        }
    }
    if (!headless_ && desc_.drawing == DrawingLevel::None && config.frame_cap_nanos == 0)
    {
        config.frame_cap_nanos = kNanosPerSecond / config.clock.tick_rate;  // with no device no present paces the loop
    }
    Configure(config, time);
    if (!headless_ && !OpenWindow())
    {
        return kExitFailure;
    }
    if (!StartGraphics() || !OnStart())
    {
        graphics_.WaitIdle();
        return kExitFailure;
    }
    if (window_ != nullptr)
    {
        // A window being resized or moved may hold the thread in the system's own loop: keep drawing from there.
        window_->SetModalLoopCallback([](void* user) { static_cast<Application*>(user)->Redraw(); }, this);
    }
    i32 result = Run();
    if (window_ != nullptr)
    {
        window_->SetModalLoopCallback(nullptr, nullptr);
    }
    if (result == 0 && Screenshot() && !TakeScreenshot())
    {
        result = kExitFailure;
    }
    OnShutdown();
    graphics_.WaitIdle();
    return result != 0 ? result : failure_;
}

bool Application::TakeScreenshot()
{
    Vector<byte> rgba;
    return graphics_.SaveScreenshot(screenshot_.View()) && graphics_.ReadScreenshot(&rgba) &&
           OnScreenshot(Span<const byte>(rgba.Data(), rgba.Size()), graphics_.TargetWidth(), graphics_.TargetHeight());
}

bool Application::StartGraphics()
{
    GraphicsDesc graphics;
    graphics.level = desc_.drawing;
    if (window_ == nullptr && !Screenshot())
    {
        graphics.level = DrawingLevel::None;  // nothing to draw to
    }
    if (graphics.level == DrawingLevel::None)
    {
        return true;
    }
    graphics.window = window_;
    graphics.settings = &settings_;
    graphics.scheduler = &Jobs();
    graphics.target_width = desc_.screenshot_width;
    graphics.target_height = desc_.screenshot_height;
    graphics.target_format = desc_.screenshot_format;
    graphics.user = this;
    graphics.setup = [](renderer::SceneFrameSetup& setup, void* user)
    { static_cast<Application*>(user)->OnSceneSetup(setup); };
    graphics.reset = [](rhi::Device* device, void* user) { static_cast<Application*>(user)->OnDeviceReset(device); };
    graphics.device_setup = [](rhi::DeviceCreateInfo& info, void* user)
    { static_cast<Application*>(user)->OnDeviceSetup(info); };
    graphics.reset_begin = [](const char* stage, void* user) { static_cast<Application*>(user)->OnResetBegin(stage); };
    graphics.reset_end = [](bool ok, void* user) { static_cast<Application*>(user)->OnResetEnd(ok); };
    return graphics_.Create(graphics);
}

void Application::Redraw()
{
    if (!Quitting())
    {
        redrawing_ = true;
        OnRender(alpha_);
        redrawing_ = false;
    }
}

}  // namespace vse::app
