// ui_demo: the Phase 15 showcase. A resizable window of the engine's own widgets (menu bar, toolbar, panels, a
// 1,000-item list, a splitter) around a viewport that shows the Phase 5 lit scene, in a window (Wayland, X11 or Win32)
// or offscreen (--screenshot). See README.md for the options and the script words.

#include "app/application.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "cstr/number.h"
#include "demo_frame.h"
#include "demo_scene.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "renderer/camera.h"
#include "renderer/shared_settings.h"
#include "rhi/adapter.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "ui/surface.h"
#include "ui_demo_app.h"
#include "ui_demo_gpu.h"
#include "ui_script.h"
#include "ui_window/os_clipboard.h"
#include "ui_window/window_adapter.h"
#include "build_paths.h"

using namespace vse;
using namespace vse::rhi;
using namespace vse::renderer;

namespace
{

constexpr f32 kShotWidth = 960.0f;  // logical units of the offscreen surface
constexpr f32 kShotHeight = 600.0f;
constexpr u32 kSceneObjects = 64;
constexpr u32 kSceneLights = 8;

struct Options
{
    bool no_vsync = false;
    bool validation = false;
    // Copies: the command line's strings go when it has been read.
    String<HeapAllocator> gpu{HeapAllocator::Default()};
    String<HeapAllocator> script{HeapAllocator::Default()};
    f32 scale = 0.0f;  // 0: the window's scale (1 for --screenshot)
};

void LogApply(const char* what, const ApplyResult& r)
{
    if (r.queued)
    {
        RhiLogV(LogVerbosity::Info, "ui_demo: %s: queued for the next frame", what);
    }
    else if (r.ok)
    {
        RhiLogV(LogVerbosity::Info, "ui_demo: %s: %s done in %.2f ms", what, CostClassName(r.performed), r.total_ms);
    }
    else
    {
        RhiLogV(LogVerbosity::Error, "ui_demo: %s: %s FAILED (%s)%s", what, CostClassName(r.performed), r.reason,
                r.rolled_back ? ", rolled back" : "");
    }
}

bool NextAdapterId(const Device& device, char* out, usize capacity)
{
    const char* current_id = device.Adapter().id;
    AdapterList list;
    if (!device.ListAdapters(&list) || list.count == 0)
    {
        return false;
    }
    u32 at = 0;
    for (u32 i = 0; i < list.count; ++i)
    {
        if (CStrCompare(list.items[i].id, current_id) == 0)
        {
            at = i;
        }
    }
    for (u32 step = 1; step <= list.count; ++step)
    {
        const AdapterInfo& a = list.items[(at + step) % list.count];
        if (a.suitable)
        {
            FormatTo(out, capacity, "%s", a.id);
            return true;
        }
    }
    return false;
}

// Through the settings system, as the renderer demo does.
// Returns whether the change was accepted and applied: a change the settings system refuses leaves the renderer's
// last-apply record as it was, which says nothing about this one.
bool ApplyWanted(app::ProgramSettings& program_settings, const char* what, const RenderSettings& wanted,
                 Renderer* renderer)
{
    Vector<vse::settings::ChangeRequest> requests;
    renderer::RenderSettingsToChanges(wanted, program_settings.GetRegistry(), &requests);
    program_settings.Get().SetCapabilityCheck(&renderer::RendererCapability, renderer);
    const vse::settings::SetResult set = program_settings.Get().Apply(requests.Data(), requests.Size(),
                                                                      &renderer::ApplySharedChange, renderer);
    if (!set.Ok())
    {
        RhiLogV(LogVerbosity::Warn, "ui_demo: %s: the change was refused (error %d)", what,
                static_cast<int>(set.error));
        return false;
    }
    if (set.changed == 0)
    {
        LogApply(what, renderer->ApplySettings(wanted));
    }
    else
    {
        LogApply(what, renderer->LastApply());
    }
    return renderer->LastApply().ok;
}

// The rendering settings dialog's side: a change goes through the settings system to the renderer, and the cost class
// is read from the registry.
class SettingsGlue final : public ui_demo::RenderSettingsHost
{
public:
    SettingsGlue(app::ProgramSettings& settings, Renderer* renderer) : settings_(settings), renderer_(renderer) {}
    bool Change(StringView key, StringView value) override
    {
        char k[48];
        char v[48];
        FormatTo(k, sizeof(k), "%.*s", static_cast<int>(key.Length()), key.Data());
        FormatTo(v, sizeof(v), "%.*s", static_cast<int>(value.Length()), value.Data());
        RenderSettings wanted = renderer_->Settings();
        const SettingId id = wanted.Registry().FindByName(k);
        if (!id.IsValid())
        {
            return false;
        }
        const SetStatus status = wanted.SetFromString(id, v);
        if (status != SetStatus::Ok && status != SetStatus::Clamped)
        {
            return false;
        }
        return ApplyWanted(settings_, k, wanted, renderer_);
    }
    StringView CostOf(StringView key) override
    {
        char k[48];
        FormatTo(k, sizeof(k), "%.*s", static_cast<int>(key.Length()), key.Data());
        RenderSettings current = renderer_->Settings();
        const SettingId id = current.Registry().FindByName(k);
        const SettingDesc* desc = id.IsValid() ? current.Registry().Find(id) : nullptr;
        return desc != nullptr ? StringView(CostClassName(desc->cost)) : StringView("unknown");
    }

private:
    app::ProgramSettings& settings_;
    Renderer* renderer_;
};

renderer_demo::SceneOptions SceneOptionsFor()
{
    renderer_demo::SceneOptions so;
    so.objects = kSceneObjects;
    so.lights = kSceneLights;
    so.asset_dir = vse::build_paths::RENDERER_DEMO_ASSET_DIR;
    so.screen = true;
    so.screen_center = Vec3(ui_demo::kWorldScreenCenter[0], ui_demo::kWorldScreenCenter[1],
                            ui_demo::kWorldScreenCenter[2]);
    so.screen_width = ui_demo::kWorldScreenWidth;
    so.screen_height = ui_demo::kWorldScreenHeight;
    return so;
}

const char kUsageFormat[] =
    "usage: %s [--backend wayland|x11|win32|cocoa] [--frames N] [--screenshot out.ppm] [--script WORDS] [--scale 1|1.25|2] [--no-vsync] [--validation] [--gpu ID|INDEX|NAME]\n"
    "  --backend B       display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "  --frames N        stop after N frames\n"
    "  --screenshot P    render offscreen, no window, and write the last frame to P (a binary PPM, 960x600 logical units)\n"
    "  --script W        run steps without a person: frame:N click:name type:text key:Name resize:WxH theme:dark|light menu:File/About drag:name:dx,dy\n"
    "                    drop:text:T drop:file:P paste:T shot:path set:key=value reset loss gpu:next quit (space separated; see README.md)\n"
    "  --scale S         the pixels per logical unit: 1, 1.25 or 2 (default: the display's, 1 with --screenshot)\n"
    "  --no-vsync        present without waiting for the display\n"
    "  --validation      enable the validation layer with synchronization validation\n"
    "  --gpu G           the GPU to use: an id, an index, or part of the name\n";

const os::CommandLineOption kCliOptions[] = {
    {"no-vsync", false}, {"validation", false}, {"gpu", true}, {"script", true}, {"scale", true}};

app::ApplicationDesc Desc()
{
    static char usage_text[4096];
    FormatTo(usage_text, sizeof(usage_text), kUsageFormat, "PROGRAM");
    app::ApplicationDesc desc;
    desc.name = "ui_demo";
    desc.headless_option = false;
    desc.usage = usage_text;
    desc.options = vse::Span<const os::CommandLineOption>(kCliOptions, sizeof(kCliOptions) / sizeof(kCliOptions[0]));
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = static_cast<u32>(kShotWidth);
    desc.screenshot_height = static_cast<u32>(kShotHeight);
    desc.screenshot_frames = 3;
    return desc;
}

// The UI gets its input once a frame, from the window's events, and draws once a frame: nothing of it runs in ticks.
class UiDemo final : public app::Application, public ui_demo::ScriptHost
{
public:
    UiDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    void OnSceneSetup(SceneFrameSetup& setup) override;
    bool OnStart() override;
    jobs::Scheduler::Config OnSchedulerConfig() override
    {
        jobs::Scheduler::Config config;
        config.pin = false;  // a demo shares the machine
        return config;
    }
    void OnDeviceReset(Device* device) override { scene_.Rebind(device); }  // also null
    void OnResetEnd(bool ok) override;
    void OnEvent(const os::InputEvent& event) override;
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(vse::Span<const byte> rgba, u32 width, u32 height) override;
    void OnShutdown() override;

private:
    void Resize(u32 width, u32 height) override
    {
        wanted_w_ = width;
        wanted_h_ = height;
    }
    void Screenshot(StringView path) override { shot_ = String<HeapAllocator>(HeapAllocator::Default(), path); }
    using app::Application::Screenshot;
    bool Other(StringView word) override;
    bool RunScript();
    void QuitWhenDone();

    Options options_;
    renderer_demo::DemoScene scene_;
    // In this order: the app borrows the surface, and the GPU parts both.
    UniquePtr<ui::Surface> surface_;
    UniquePtr<ui_demo::UiDemoApp> app_;
    UniquePtr<SettingsGlue> settings_glue_;
    ui::WindowAdapter adapter_;
    UniquePtr<ui::OsClipboard> clipboard_;
    UniquePtr<ui::WindowPointerLock> pointer_lock_;
    ui_demo::UiDemoGpu gpu_;
    ui_demo::UiScript script_;
    String<HeapAllocator> shot_{HeapAllocator::Default()};  // the picture a `shot:` word asked for
    f32 shot_scale_ = 1.0f;
    u32 wanted_w_ = 0;
    u32 wanted_h_ = 0;
    f64 seconds_ = 0.0;  // since the window opened
    double previous_ = 0.0;
    long frames_ = 0;  // pictures drawn: what the script's `frame:` words count
};

bool UiDemo::Other(StringView word)
{
    Renderer* renderer = Gpu().Scene()->GetRenderer();
    if (renderer == nullptr)
    {
        return false;
    }
    char text[256];
    const usize n = word.Length() < sizeof(text) - 1 ? word.Length() : sizeof(text) - 1;
    MemCopy(text, word.Data(), n);
    text[n] = '\0';
    if (CStrCompareN(text, "set:", 4) == 0)
    {
        RenderSettings wanted = renderer->Settings();
        const char* eq = CStrFindChar(text + 4, '=');
        if (eq == nullptr)
        {
            return false;
        }
        char key[64];
        if (static_cast<usize>(eq - (text + 4)) >= sizeof(key))
        {
            return false;
        }
        MemCopy(key, text + 4, static_cast<usize>(eq - (text + 4)));
        key[eq - (text + 4)] = '\0';
        const SettingId id = wanted.Registry().FindByName(key);
        if (!id.IsValid())
        {
            return false;
        }
        const SetStatus status = wanted.SetFromString(id, eq + 1);
        if (status != SetStatus::Ok && status != SetStatus::Clamped)
        {
            return false;
        }
        ApplyWanted(Settings(), text, wanted, renderer);
        return true;
    }
    if (CStrCompare(text, "reset") == 0)
    {
        LogApply("reset", renderer->ForceDeviceReset());
        return true;
    }
    if (CStrCompare(text, "loss") == 0)
    {
        if (renderer->GetDevice() != nullptr)
        {
            renderer->GetDevice()->InjectDeviceLoss();
        }
        return true;
    }
    if (CStrCompare(text, "gpu:next") == 0)
    {
        char id[64];
        if (renderer->GetDevice() == nullptr || !NextAdapterId(*renderer->GetDevice(), id, sizeof(id)))
        {
            return true;
        }
        RenderSettings wanted = renderer->Settings();
        wanted.SetText(renderer::settings::kAdapter, id);
        ApplyWanted(Settings(), text, wanted, renderer);
        return true;
    }
    return false;
}

bool UiDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    const auto usage_error = []
    {
        out::PrintError(kUsageFormat, "ui_demo");
        return false;
    };
    if (line.ArgCount() != 0)
    {
        return usage_error();
    }
    StringView value;
    options_.no_vsync = line.HasFlag("no-vsync");
    options_.validation = line.HasFlag("validation");
    if (line.TryGetOption("gpu", value))
    {
        options_.gpu = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if (line.TryGetOption("script", value))
    {
        options_.script = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if (line.TryGetOption("scale", value))
    {
        options_.scale = static_cast<f32>(CStrToDouble(value.Data()));
        if (options_.scale != 1.0f && options_.scale != 1.25f && options_.scale != 2.0f)
        {
            return usage_error();
        }
    }
    if (options_.no_vsync)
    {
        Settings().SetLegacy("renderer.present_mode", "immediate", "--no-vsync");
    }
    if (options_.validation)
    {
        Settings().SetLegacy("renderer.validation", "on", "--validation");
        Settings().SetLegacy("renderer.sync_validation", "true", "--validation");
    }
    if (options_.gpu.Length() != 0)
    {
        Settings().SetLegacy("renderer.adapter", options_.gpu.CStr(), "--gpu");
    }
    return true;
}

void UiDemo::OnSceneSetup(SceneFrameSetup& setup)
{
    setup.max_objects = kSceneObjects + 17;
    setup.max_lights = kSceneLights + 2;
}

bool UiDemo::OnStart()
{
    os::Window* window = Window();
    Format format = Format::RGBA8_SRGB;
    if (window == nullptr)
    {
        shot_scale_ = options_.scale > 0.0f ? options_.scale : 1.0f;
        if (!Gpu().ResizeTarget(static_cast<u32>(LRound(kShotWidth * shot_scale_)),
                                static_cast<u32>(LRound(kShotHeight * shot_scale_))))
        {
            return false;
        }
        surface_ = MakeUnique<ui::Surface>(kShotWidth, kShotHeight, shot_scale_);
    }
    else
    {
        format = Gpu().Swapchain()->ImageFormat();
        const f32 scale = options_.scale > 0.0f ? options_.scale : window->ContentScale();
        surface_ = MakeUnique<ui::Surface>(static_cast<f32>(window->Width()) / scale,
                                           static_cast<f32>(window->Height()) / scale, scale);
    }
    renderer_demo::DemoFrame& frame = *Gpu().Scene();
    renderer_demo::SceneOptions so = SceneOptionsFor();
    so.resources = &Gpu().Resources();
    if (!scene_.Create(Gpu().Device(), frame.Materials(), frame.Templates(), so) ||
        !gpu_.Create(Gpu().Device(), &Gpu().Resources(), &frame, &scene_, vse::build_paths::LIBERATION_SANS_FONT_FILE,
                     format))
    {
        RhiLogV(LogVerbosity::Error, "ui_demo: could not create the frame, the scene or the UI renderer");
        return false;
    }
    app_ = MakeUnique<ui_demo::UiDemoApp>(surface_.Get());
    gpu_.Attach(app_.Get(), surface_.Get());
    if (window != nullptr)
    {
        settings_glue_ = MakeUnique<SettingsGlue>(Settings(), frame.GetRenderer());
        app_->SetRenderSettingsHost(settings_glue_.Get());
        adapter_.SetFollowWindowScale(options_.scale == 0.0f);
        clipboard_ = MakeUnique<ui::OsClipboard>(window);
        pointer_lock_ = MakeUnique<ui::WindowPointerLock>(window);
        surface_->SetClipboard(clipboard_.Get());
        adapter_.SetClipboard(clipboard_.Get());
        surface_->SetPointerLockHost(pointer_lock_.Get());
        adapter_.EnableDrops(*window);
        previous_ = static_cast<double>(os::MonotonicTimeNanos()) * 1e-9;
    }
    if (options_.script.Length() != 0)
    {
        script_.Parse(options_.script.View());
    }
    return true;
}

void UiDemo::OnResetEnd(bool ok)
{
    if (!ok)
    {
        RhiLogV(LogVerbosity::Warn, "ui_demo: the change did not work; the previous settings are back");
    }
}

void UiDemo::OnEvent(const os::InputEvent& event)
{
    if (Window() != nullptr)
    {
        adapter_.Post(*Window(), *surface_, event);
    }
}

bool UiDemo::RunScript()
{
    if (script_.Done() || script_.Run(app_.Get(), surface_.Get(), this, frames_))
    {
        return true;
    }
    RhiLogV(LogVerbosity::Error, "ui_demo: %s", script_.LastError().Data());
    Quit(kExitFailure);
    return false;
}

// A minimized window is not drawn; the script's frames go on.
void UiDemo::OnFrame(f64)
{
    if (Window() == nullptr || !Window()->IsMinimized() || !RunScript())
    {
        return;
    }
    ++frames_;
    QuitWhenDone();
}

void UiDemo::QuitWhenDone()
{
    // A script without a frame count ends the program with its last word.
    if (app_->QuitRequested() || (options_.script.Length() != 0 && script_.Done() && Frames() == 0))
    {
        Quit(0);
    }
}

void UiDemo::OnRender(f32)
{
    os::Window* window = Window();
    if (window == nullptr)
    {
        // A screenshot is `--frames` pictures, neither more nor fewer: the script counts them.
        if (static_cast<u64>(frames_) >= Frames() || !RunScript())
        {
            return;
        }
        if (wanted_w_ != 0)
        {  // resize:WxH
            surface_->Resize(static_cast<f32>(wanted_w_), static_cast<f32>(wanted_h_), shot_scale_);
            const bool ok = Gpu().ResizeTarget(static_cast<u32>(LRound(static_cast<f32>(wanted_w_) * shot_scale_)),
                                               static_cast<u32>(LRound(static_cast<f32>(wanted_h_) * shot_scale_)));
            wanted_w_ = wanted_h_ = 0;
            if (!ok)
            {
                Quit(kExitFailure);
                return;
            }
        }
        gpu_.Update(0.016f);
        if (DrawAt(scene_.Scene(), gpu_.MakeCamera(), 0.5f, 0.016f) != FrameStatus::Ok)
        {
            if (!Quitting())  // a lost device already chose its own exit code
            {
                Quit(kExitFailure);
            }
            return;
        }
        ++frames_;
        if (shot_.Length() != 0)
        {
            if (!Gpu().SaveScreenshot(shot_.View()))
            {
                Quit(kExitFailure);
                return;
            }
            RhiLogV(LogVerbosity::Info, "ui_demo: wrote %s (%ux%u)", shot_.CStr(), Gpu().TargetWidth(),
                    Gpu().TargetHeight());
            shot_.Clear();
        }
        if (app_->QuitRequested())
        {
            Quit(0);
        }
        return;
    }
    if (Frames() != 0 && static_cast<u64>(frames_) >= Frames())
    {
        return;  // a resize may ask for pictures past the count
    }
    const double now = static_cast<double>(os::MonotonicTimeNanos()) * 1e-9;
    const f32 dt = static_cast<f32>(now - previous_ < 0.1 ? now - previous_ : 0.1);
    previous_ = now;
    seconds_ += static_cast<f64>(dt);
    // While a resize holds the thread no frame reads the window's events: the surface takes them here to follow.
    adapter_.PumpInto(*window, *surface_);
    if (!RunScript())
    {
        return;
    }
    if (wanted_w_ != 0)
    {  // a window cannot be resized from here on every display backend
        RhiLogV(LogVerbosity::Warn, "ui_demo: resize:%ux%u is for --screenshot; the window keeps its size", wanted_w_,
                wanted_h_);
        wanted_w_ = wanted_h_ = 0;
    }
    gpu_.Update(dt);
    adapter_.UpdateCursor(*window, *surface_);
    const FrameStatus status = DrawAt(scene_.Scene(), gpu_.MakeCamera(), static_cast<f32>(seconds_), dt);
    if (status == FrameStatus::Failed || Quitting())
    {
        return;
    }
    if (status == FrameStatus::DeviceLost)
    {
        RhiLogV(LogVerbosity::Warn, "ui_demo: the GPU device was lost; recovering");
    }
    ++frames_;
    QuitWhenDone();
}

bool UiDemo::OnScreenshot(vse::Span<const byte>, u32 width, u32 height)
{
    if (!script_.Done() && !app_->QuitRequested())
    {
        RhiLogV(LogVerbosity::Warn,
                "ui_demo: the script has words left after %ld frames (raise --frames or lower its frame: words)",
                frames_);
    }
    RhiLogV(LogVerbosity::Info, "ui_demo: wrote %s (%ux%u)", ScreenshotPath(), width, height);
    return true;
}

void UiDemo::OnShutdown()
{
    Gpu().WaitIdle();
    gpu_.Destroy();
    scene_.Destroy();
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);
    UiDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
