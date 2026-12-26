// renderer_demo: the Phase 5 showcase. A few hundred lit objects in eight materials, hundreds of point lights and a
// sun, drawn by the deferred renderer (G-buffer, light volumes, ACES tonemap) into a window (Wayland, X11 or Win32), or
// offscreen. Tab switches between the orbit and fly cameras. See README.md for the options and controls.

#include "app/application.h"
#include "containers/unique_ptr.h"
#include "debug/program_setup.h"
#include "lang/scalar.h"
#include "log/output.h"

#include "os/console.h"
#include "cstr/cstr.h"

#include "renderer/shared_settings.h"
#include "textures.h"
#include "io/file_system.h"
#include "containers/vector.h"
#include "demo_frame.h"
#include "demo_scene.h"
#include "os/os.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "renderer/camera.h"
#include "renderer/render_settings.h"
#include "renderer/renderer.h"
#include "rhi/backend_registry.h"
#include "rhi/adapter.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "cstr/number.h"
#include "build_paths.h"

using namespace vse;
using namespace vse::rhi;
using namespace vse::renderer;
using namespace renderer_demo;

namespace
{

constexpr int kExitOk = 0;
constexpr int kExitFailure = 1;  // the backend or its GPUs could not be listed
// (3: the GPU device was lost; app::Application::kExitDeviceLost)

// Memory must not grow by more than this between frame 100 and the last frame of a run of at least kMemoryCheckFrames
// frames.
constexpr long kMemoryCheckStart = 100;
constexpr long kMemoryCheckFrames = 200;
constexpr long kMemoryGrowthLimitKiB = 8 * 1024;

constexpr u32 kShotWidth = 640;
constexpr u32 kShotHeight = 360;

struct Options
{
    bool no_vsync = false;
    bool validation = false;
    long objects = 540;
    long lights = 300;
    f64 origin_offset = 0.0;  // --origin-offset: the scene stands this many world units from the origin on every axis
    int gbuffer_layer = -1;
    long inject_device_loss = 0;
    long inject_oom = 0;
    // Copies: the command line's strings go when it has been read.
    String<HeapAllocator> gpu{HeapAllocator::Default()};     // --gpu: an adapter id, an index or part of a name
    String<HeapAllocator> script{HeapAllocator::Default()};  // --script: the live paths without a keyboard
    String<HeapAllocator> text{
        HeapAllocator::Default()};  // --text: the overlay's greeting (default "Hello, world!"); in
    bool has_text = false;          // --screenshot it also switches the overlay on
    bool list_gpus = false;         // --list-gpus
    bool prewarm = false;           // --prewarm: rebuild every pipeline inside a reset instead of on first use
};

double NowSeconds()
{
    return static_cast<double>(os::MonotonicTimeNanos()) * 1e-9;
}

f32 Clamp(f32 v, f32 lo, f32 hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// Orbit around the middle of the scene, or fly with WASD: one object, switched with Tab.
class CameraController
{
public:
    explicit CameraController(const DemoScene& scene) : radius_(scene.Radius())
    {
        distance_ = radius_ * 1.1f;
        fly_position_ = Vec3(0, 3, radius_ * 0.8f);
    }

    // Whether the camera jumped since the last call: the temporal filter's history is then of somewhere else.
    bool TakeJump()
    {
        const bool jumped = jumped_;
        jumped_ = false;
        return jumped;
    }

    void Update(const os::InputState& input, f32 dt)
    {
        const os::KeyboardState& keys = input.keyboard;
        if (keys.IsDown(os::Key::Tab) && !tab_was_down_)
        {
            fly_ = !fly_;
            jumped_ = true;
        }
        tab_was_down_ = keys.IsDown(os::Key::Tab);
        const f32 turn = ((keys.IsDown(os::Key::Right) ? 1.0f : 0.0f) - (keys.IsDown(os::Key::Left) ? 1.0f : 0.0f)) *
                         1.2f * dt;
        const f32 tilt = ((keys.IsDown(os::Key::Up) ? 1.0f : 0.0f) - (keys.IsDown(os::Key::Down) ? 1.0f : 0.0f)) *
                         0.8f * dt;
        f32 dyaw = turn, dpitch = tilt;
        if (input.IsMouseDown(os::kMouseLeft))
        {
            if (dragging_)
            {
                dyaw += static_cast<f32>(input.mouse_x - drag_x_) * -0.005f;
                dpitch += static_cast<f32>(input.mouse_y - drag_y_) * 0.005f;
            }
            dragging_ = true;
            drag_x_ = input.mouse_x;
            drag_y_ = input.mouse_y;
        }
        else
        {
            dragging_ = false;
        }
        if (fly_)
        {
            yaw_ += dyaw;
            pitch_ = Clamp(pitch_ + dpitch, -1.4f, 1.4f);
            const f32 speed = (keys.IsDown(os::Key::LeftShift) ? 30.0f : 10.0f) * dt;
            const Vec3 forward(Sin(yaw_) * Cos(pitch_), Sin(pitch_), -Cos(yaw_) * Cos(pitch_));
            const Vec3 right(Cos(yaw_), 0, Sin(yaw_));
            Vec3 move(0, 0, 0);
            if (keys.IsDown(os::Key::W))
            {
                move = move + forward;
            }
            if (keys.IsDown(os::Key::S))
            {
                move = move - forward;
            }
            if (keys.IsDown(os::Key::D))
            {
                move = move + right;
            }
            if (keys.IsDown(os::Key::A))
            {
                move = move - right;
            }
            if (keys.IsDown(os::Key::Space))
            {
                move = move + Vec3(0, 1, 0);
            }
            if (keys.IsDown(os::Key::E))
            {
                move = move + Vec3(0, 1, 0);
            }
            if (keys.IsDown(os::Key::Q))
            {
                move = move - Vec3(0, 1, 0);
            }
            fly_position_ = fly_position_ + move * speed;
        }
        else
        {
            orbit_yaw_ += dyaw;
            orbit_pitch_ = Clamp(orbit_pitch_ + dpitch, 0.05f, 1.45f);
            distance_ = Clamp(distance_ - static_cast<f32>(input.scroll_dy) * radius_ * 0.05f, 4.0f, radius_ * 3.0f);
        }
    }

    Camera Get(f32 aspect) const
    {
        Camera cam;
        if (fly_)
        {
            const Vec3 forward(Sin(yaw_) * Cos(pitch_), Sin(pitch_), -Cos(yaw_) * Cos(pitch_));
            cam = MakeLookAtCamera(fly_position_, fly_position_ + forward, Vec3(0, 1, 0));
        }
        else
        {
            const Vec3 eye(distance_ * Cos(orbit_pitch_) * Sin(orbit_yaw_), distance_ * Sin(orbit_pitch_),
                           distance_ * Cos(orbit_pitch_) * Cos(orbit_yaw_));
            cam = MakeLookAtCamera(eye, Vec3(0, 0.5f, 0), Vec3(0, 1, 0));
        }
        cam.aspect = aspect;
        cam.fov_y = 0.9f;
        cam.near_plane = 0.1f;
        cam.far_plane = radius_ * 6.0f + 60.0f;
        return cam;
    }

private:
    f32 radius_;
    bool jumped_ = false;
    bool fly_ = false;
    bool tab_was_down_ = false;
    f32 orbit_yaw_ = 0.55f;
    f32 orbit_pitch_ = 0.5f;
    f32 distance_ = 20.0f;
    f32 yaw_ = 0.0f;
    f32 pitch_ = -0.2f;
    Vec3 fly_position_ = Vec3(0, 3, 20);
    bool dragging_ = false;
    f64 drag_x_ = 0.0;
    f64 drag_y_ = 0.0;
};

SceneOptions SceneOptionsFor(const Options& options)
{
    SceneOptions so;
    so.objects = static_cast<u32>(options.objects);
    so.lights = static_cast<u32>(options.lights);
    so.origin_offset = Vec3d(options.origin_offset, options.origin_offset, options.origin_offset);
    so.asset_dir = vse::build_paths::RENDERER_DEMO_ASSET_DIR;
    return so;
}

int ListGpus(app::ProgramSettings& program_settings)
{
    DeviceCreateInfo info;                         // headless: the list does not depend on a window
    program_settings.FillDeviceCreateInfo(&info);  // the backend
    char why[256] = {};
    const BackendDescriptor* backend = ResolveBackend(info.backend, why, sizeof(why));
    if (backend == nullptr)
    {
        out::PrintError("renderer_demo: cannot list the GPUs: %s\n", why);
        return kExitFailure;
    }
    AdapterList list;
    if (!EnumerateAdapters(info, &list))
    {
        out::PrintError("renderer_demo: cannot list the %s GPUs\n", backend->name);
        return kExitFailure;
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
    return kExitOk;
}

// What the keys and the script do to the settings. Each returns the settings to apply.
void CycleEnum(RenderSettings* s, SettingId id)
{
    const SettingDesc* d = s->Registry().Find(id);
    s->SetEnum(id, (s->GetEnum(id) + 1) % d->enum_count);
}

// Picks the next suitable adapter after the one in use, as an id for the `adapter` setting.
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

void LogApply(const char* what, const ApplyResult& r)
{
    for (u32 i = 0; i < r.change.restart_count; ++i)
    {  // the backend: chosen at start, stored for the next one
        RhiLogV(LogVerbosity::Info, "renderer_demo: %s: '%s' takes effect at the next start", what,
                renderer::SettingsRegistry::Builtin().Find(r.change.restart[i])->name);
    }
    if (r.queued)
    {
        RhiLogV(LogVerbosity::Info, "renderer_demo: %s: queued for the next frame", what);
    }
    else if (!r.change.Any() && r.ok && r.performed == CostClass::None)
    {
        if (r.change.restart_count != 0)
        {
            return;
        }
        RhiLogV(LogVerbosity::Info, "renderer_demo: %s: nothing changed", what);
    }
    else if (r.ok)
    {
        RhiLogV(LogVerbosity::Info,
                "renderer_demo: %s: %s done in %.2f ms (release %.2f, device %.2f, swapchain %.2f, rebuild %.2f)", what,
                CostClassName(r.performed), r.total_ms, r.release_ms, r.device_ms, r.swapchain_ms, r.rebuild_ms);
        if (r.performed == CostClass::DeviceReset)
        {
            RhiLogV(
                LogVerbosity::Info,
                "renderer_demo: %s: reset split: owners release %.2f, destroy old device %.2f, create device %.2f, swapchain %.2f, owners rebuild %.2f ms",
                what, r.reset.release_ms, r.reset.destroy_ms, r.reset.create_device_ms, r.reset.create_swapchain_ms,
                r.reset.rebuild_ms);
        }
    }
    else
    {
        RhiLogV(LogVerbosity::Error, "renderer_demo: %s: %s FAILED (%s)%s%s", what, CostClassName(r.performed),
                r.reason, r.rolled_back ? ", rolled back" : "", r.device_lost ? ", device lost" : "");
    }
}

// Splits the script into words and runs them one at a time: `frame:N` runs until N frames were drawn, `set:key=value`
// applies a setting, `reset` forces a device reset, `gpu:next` moves to the next adapter, `loss` loses the device,
// `quit` stops.
struct Script
{
    char text[4096] = {};
    char* words[512] = {};
    int count = 0;
    int next = 0;
    long wait_until = 0;
    void Parse(const char* source)
    {
        FormatTo(text, sizeof(text), "%s", source);
        for (char* p = text; *p != '\0' && count < 512;)
        {
            while (*p == ' ')
            {
                ++p;
            }
            if (*p == '\0')
            {
                break;
            }
            words[count++] = p;
            while (*p != ' ' && *p != '\0')
            {
                ++p;
            }
            if (*p == ' ')
            {
                *p++ = '\0';
            }
        }
    }
};

app::ApplicationDesc Desc();

class RendererDemo final : public app::Application
{
public:
    RendererDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    bool OnCommandOnly(i32* exit_code) override;
    void OnDeviceSetup(DeviceCreateInfo& info) override;
    void OnSceneSetup(SceneFrameSetup& setup) override;
    bool OnStart() override;
    jobs::Scheduler::Config OnSchedulerConfig() override
    {
        jobs::Scheduler::Config config;
        config.pin = false;  // a demo shares the machine
        return config;
    }
    void OnResetBegin(const char* stage) override;
    void OnResetEnd(bool ok) override;
    void OnDeviceReset(Device* device) override { scene_.Rebind(device); }  // also null: it must not keep the old one
    void OnInput(const app::Input& input) override;
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(vse::Span<const byte> rgba, u32 width, u32 height) override;
    void OnShutdown() override;

private:
    void Apply(const char* what, const RenderSettings& wanted);
    void RunScript();
    void SetOverlay();

    Options options_;
    DemoScene scene_;  // destroyed before the frame, whose materials it uses
    UniquePtr<CameraController> controller_;
    Script script_;
    char status_line_[384] = {};
    double start_ = 0.0;
    double previous_ = 0.0;
    double window_start_ = 0.0;
    double measure_start_ = 0.0;
    u64 window_frames_ = 0;
    long frames_ = 0;
    long rss_at_start_ = 0;
    bool overlay_on_ = true;
    bool measure_next_frame_ = false;
    bool lost_ = false;  // the last frame lost the device for good
};

void RendererDemo::SetOverlay()
{
    const char* greeting = options_.has_text ? options_.text.CStr() : "Hello, world!";
    Gpu().Scene()->SetOverlay(overlay_on_, StringView(greeting, CStrLength(greeting)),
                              StringView(status_line_, CStrLength(status_line_)));
}

void RendererDemo::Apply(const char* what, const RenderSettings& wanted)
{
    Renderer& renderer = *Gpu().Scene()->GetRenderer();
    const double t = NowSeconds();
    // Through the settings system: the change is validated, layered (and so saved by --save-settings style
    // code), announced, and the renderer applies it with the cheapest sufficient action; a failure rolls
    // the setting back.
    Vector<vse::settings::ChangeRequest> requests;
    renderer::RenderSettingsToChanges(wanted, Settings().GetRegistry(), &requests);
    Settings().Get().SetCapabilityCheck(&renderer::RendererCapability, &renderer);
    const vse::settings::SetResult set = Settings().Get().Apply(requests.Data(), requests.Size(),
                                                                &renderer::ApplySharedChange, &renderer);
    if (set.error == vse::settings::SetError::ApplyFailed)
    {  // the renderer was asked and said no; the setting is rolled back
        LogApply(what, renderer.LastApply());
        return;
    }
    if (!set.Ok())
    {  // refused before the renderer was asked (a missing capability, a value outside the range): say why,
       // change nothing
        RhiLogV(LogVerbosity::Warn, "renderer_demo: %s: the settings system refused the change (error %d, value %s)",
                what, static_cast<int>(set.error), vse::settings::ValueErrorName(set.value));
        return;
    }
    ApplyResult unchanged;  // nothing differed: the renderer reports "ok, nothing to do"
    if (set.Ok() && set.changed == 0)
    {
        unchanged = renderer.ApplySettings(wanted);
    }
    const ApplyResult& r = set.Ok() && set.changed == 0 ? unchanged : renderer.LastApply();
    LogApply(what, r);
    if (r.ok && r.performed >= CostClass::Swapchain)
    {
        measure_next_frame_ = true;
        measure_start_ = t;
    }
}

void RendererDemo::RunScript()
{
    Renderer& renderer = *Gpu().Scene()->GetRenderer();
    // Script words that are due.
    while (script_.next < script_.count && frames_ >= script_.wait_until)
    {
        const char* word = script_.words[script_.next++];
        if (CStrCompareN(word, "frame:", 6) == 0)
        {
            script_.wait_until = CStrToLong(word + 6);
        }
        else if (CStrCompareN(word, "set:", 4) == 0)
        {
            RenderSettings wanted = renderer.Settings();
            const char* eq = CStrFindChar(word + 4, '=');
            char key[64];
            bool applied = false;
            if (eq != nullptr && static_cast<usize>(eq - (word + 4)) < sizeof(key))
            {
                MemCopy(key, word + 4, static_cast<usize>(eq - (word + 4)));
                key[eq - (word + 4)] = '\0';
                const SettingId id = wanted.Registry().FindByName(key);
                if (id.IsValid())
                {
                    const SetStatus status = wanted.SetFromString(id, eq + 1);
                    if (status == SetStatus::Ok || status == SetStatus::Clamped)
                    {
                        Apply(word, wanted);
                        applied = true;
                    }
                }
            }
            if (!applied)
            {
                RhiLogV(LogVerbosity::Error, "renderer_demo: script: bad setting '%s' (use set:key=value)", word + 4);
            }
        }
        else if (CStrCompare(word, "reset") == 0)
        {
            const double t = NowSeconds();
            const ApplyResult r = renderer.ForceDeviceReset();
            LogApply("reset", r);
            if (r.ok)
            {
                measure_next_frame_ = true;
                measure_start_ = t;
            }
        }
        else if (CStrCompare(word, "gpu:next") == 0)
        {
            char id[64];
            if (renderer.GetDevice() == nullptr)
            {
                RhiLogV(LogVerbosity::Warn, "renderer_demo: script: gpu:next skipped (no device right now)");
            }
            else if (NextAdapterId(*renderer.GetDevice(), id, sizeof(id)))
            {
                RenderSettings wanted = renderer.Settings();
                wanted.SetText(renderer::settings::kAdapter, id);
                Apply("gpu:next", wanted);
            }
        }
        else if (CStrCompare(word, "loss") == 0)
        {
            if (renderer.GetDevice() != nullptr)
            {
                renderer.GetDevice()->InjectDeviceLoss();
            }
            else
            {
                RhiLogV(LogVerbosity::Warn, "renderer_demo: script: loss skipped (no device right now)");
            }
        }
        else if (CStrCompareN(word, "crash:", 6) == 0)
        {
            // A crash in the middle of a run that already reset the device: the report must show the epoch
            // and the reset count.
            const char* kind = word + 6;
            vse::debug::RunCrashTest(CStrCompare(kind, "segv") == 0     ? vse::debug::CrashTestKind::Segv
                                     : CStrCompare(kind, "assert") == 0 ? vse::debug::CrashTestKind::Assert
                                                                        : vse::debug::CrashTestKind::Abort);
        }
        else if (CStrCompare(word, "overlay") == 0)
        {  // the F11 key, for scripts: toggles the text overlay
            overlay_on_ = !overlay_on_;
            SetOverlay();
            RhiLogV(LogVerbosity::Info, "renderer_demo: the text overlay is %s", overlay_on_ ? "on" : "off");
        }
        else if (CStrCompare(word, "quit") == 0)
        {
            Quit(kExitOk);
        }
        else
        {
            RhiLogV(LogVerbosity::Error, "renderer_demo: script: unknown word '%s'", word);
        }
    }
}

bool RendererDemo::OnCommandOnly(i32* exit_code)
{
    if (!options_.list_gpus)
    {
        return false;
    }
    *exit_code = ListGpus(Settings());
    return true;
}

void RendererDemo::OnDeviceSetup(DeviceCreateInfo& info)
{
    info.faults.lose_device_at_frame = static_cast<u32>(options_.inject_device_loss);
    info.faults.fail_allocations_from = static_cast<u32>(options_.inject_oom);
}

void RendererDemo::OnSceneSetup(SceneFrameSetup& setup)
{
    const SceneOptions so = SceneOptionsFor(options_);
    setup.max_objects = so.objects + 16;
    setup.max_lights = so.lights + 2;
    setup.gbuffer_layer = options_.gbuffer_layer;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
    setup.prewarm_pipelines = options_.prewarm;
    if (options_.inject_device_loss != 0)
    {
        setup.recovery.max_attempts = 0;  // the injected loss is the terminal kind the tests expect
    }
}

bool RendererDemo::OnStart()
{
    SceneOptions so = SceneOptionsFor(options_);
    so.resources = &Gpu().Resources();
    if (!scene_.Create(Gpu().Device(), Gpu().Scene()->Materials(), Gpu().Scene()->Templates(), so))
    {
        RhiLogV(LogVerbosity::Error, "renderer_demo: could not create the target or the scene");
        return false;
    }
    if (Screenshot())
    {
        if (options_.has_text)
        {
            Gpu().Scene()->SetOverlay(true, options_.text.View(), StringView("screenshot"));
        }
        return true;
    }
    if (options_.script.Length() != 0)
    {
        script_.Parse(options_.script.CStr());
    }
    RhiLogV(
        LogVerbosity::Info,
        "renderer_demo keys: F1 vsync, F2 validation, F3 next GPU, F4 render scale, F5 fullscreen, F6 swapchain format, F7 shader quality, F9 force reset, F10 lose the device, F11 text overlay");
    SetOverlay();
    controller_ = MakeUnique<CameraController>(scene_);
    start_ = NowSeconds();
    window_start_ = start_;
    previous_ = start_;
    return true;
}

void RendererDemo::OnResetBegin(const char* stage)
{
    RhiLogV(LogVerbosity::Info, "renderer_demo: changing settings (%s): the window keeps its last picture", stage);
}

void RendererDemo::OnResetEnd(bool ok)
{
    scene_.Rebind(Gpu().Device());
    if (!ok)
    {
        RhiLogV(LogVerbosity::Warn, "renderer_demo: the change did not work; the previous settings are back");
    }
}

void RendererDemo::OnInput(const app::Input& input)
{
    if (Window() == nullptr || options_.script.Length() != 0)
    {
        return;
    }
    Renderer& renderer = *Gpu().Scene()->GetRenderer();
    // The live keys: one action per press.
    const os::Key function_keys[] = {os::Key::F1, os::Key::F2, os::Key::F3, os::Key::F4,  os::Key::F5, os::Key::F6,
                                     os::Key::F7, os::Key::F8, os::Key::F9, os::Key::F10, os::Key::F11};
    for (int k = 0; k < 11; ++k)
    {
        if (input.edges.Pressed(function_keys[k]))
        {
            RenderSettings wanted = renderer.Settings();
            char id[64];
            switch (k)
            {
            case 0:
                wanted.SetEnum(renderer::settings::kPresentMode,
                               wanted.GetEnum(renderer::settings::kPresentMode) == 0 ? 2 : 0);
                Apply("F1 vsync", wanted);
                break;
            case 1:
                wanted.SetEnum(renderer::settings::kValidation,
                               wanted.GetEnum(renderer::settings::kValidation) == 2 ? 1 : 2);
                wanted.SetBool(renderer::settings::kSyncValidation,
                               wanted.GetEnum(renderer::settings::kValidation) == 2);
                Apply("F2 validation", wanted);
                break;
            case 2:
                if (renderer.GetDevice() != nullptr && NextAdapterId(*renderer.GetDevice(), id, sizeof(id)))
                {
                    wanted.SetText(renderer::settings::kAdapter, id);
                    Apply("F3 next GPU", wanted);
                }
                break;
            case 3:
                wanted.SetFloat(renderer::settings::kRenderScale,
                                wanted.GetFloat(renderer::settings::kRenderScale) >= 2.0f
                                    ? 0.5f
                                    : wanted.GetFloat(renderer::settings::kRenderScale) * 2.0f);
                Apply("F4 render scale", wanted);
                break;
            case 4:
                wanted.SetBool(renderer::settings::kFullscreen, !wanted.GetBool(renderer::settings::kFullscreen));
                Apply("F5 fullscreen", wanted);
                break;
            case 5:
                CycleEnum(&wanted, renderer::settings::kSwapchainFormat);
                Apply("F6 swapchain format", wanted);
                break;
            case 6:
                CycleEnum(&wanted, renderer::settings::kShaderQuality);
                Apply("F7 shader quality", wanted);
                break;
            case 8:
            {
                const double t = NowSeconds();
                const ApplyResult r = renderer.ForceDeviceReset();
                LogApply("F9 force reset", r);
                if (r.ok)
                {
                    measure_next_frame_ = true;
                    measure_start_ = t;
                }
                break;
            }
            case 9:
                if (renderer.GetDevice() != nullptr)
                {
                    renderer.GetDevice()->InjectDeviceLoss();
                    RhiLogV(LogVerbosity::Info, "renderer_demo: F10: the device was told it is lost");
                }
                break;
            case 10:
                overlay_on_ = !overlay_on_;
                SetOverlay();
                RhiLogV(LogVerbosity::Info, "renderer_demo: the text overlay is %s", overlay_on_ ? "on" : "off");
                break;
            default: break;
            }
        }
    }
}

void RendererDemo::OnFrame(f64)
{
    if (Window() != nullptr)
    {
        RunScript();
        if (Window()->IsMinimized())
        {
            ++frames_;  // nothing is drawn, but the script's frames go on
        }
    }
}

void RendererDemo::OnRender(f32)
{
    if (Frames() != 0 && static_cast<u64>(frames_) >= Frames())
    {
        return;  // --frames is a number of pictures, neither more nor fewer
    }
    if (Screenshot())
    {
        // A fixed moment and camera, so the picture is the same each run.
        scene_.Animate(0.5f);
        Camera camera = scene_.OverviewCamera(Gpu().AspectRatio());
        FitCameraDepthRange(scene_.Scene(), &camera, 0.1f);
        DrawAt(scene_.Scene(), camera, 0.5f, 0.016f);
        ++frames_;
        return;
    }
    if (lost_)
    {
        return;
    }
    Renderer& renderer = *Gpu().Scene()->GetRenderer();
    const double now_time = NowSeconds();
    const f32 dt = static_cast<f32>(now_time - previous_ < 0.1 ? now_time - previous_ : 0.1);
    previous_ = now_time;
    controller_->Update(InputNow(), dt);
    if (controller_->TakeJump())
    {
        Gpu().Scene()->CutHistory();
    }
    const f32 seconds = static_cast<f32>(now_time - start_);
    scene_.Animate(seconds);
    Camera camera = controller_->Get(Gpu().AspectRatio());
    FitCameraDepthRange(scene_.Scene(), &camera, 0.1f);
    // The display's scale changes when the window moves to another monitor.
    Gpu().Scene()->SetOverlayScale(Window()->ContentScale());
    const FrameStatus status = DrawAt(scene_.Scene(), camera, seconds, dt);
    if (status == FrameStatus::DeviceLost)
    {
        lost_ = Quitting();
        if (!lost_)
        {
            RhiLogV(LogVerbosity::Warn, "renderer_demo: the GPU device was lost; recovering");
            ++frames_;
        }
        return;
    }
    if (status == FrameStatus::Failed)
    {
        return;
    }
    if (status == FrameStatus::Skipped)
    {  // minimized or recovering; it still counts toward --frames
        ++frames_;
        return;
    }
    if (measure_next_frame_)
    {
        RhiLogV(LogVerbosity::Info, "renderer_demo: first good frame %.2f ms after the change was asked for",
                (NowSeconds() - measure_start_) * 1000.0);
        measure_next_frame_ = false;
    }
    ++frames_;
    ++window_frames_;
    if (rss_at_start_ == 0 && frames_ >= kMemoryCheckStart)
    {
        rss_at_start_ = static_cast<long>(os::ResidentMemoryKiB());
    }
    const double now = NowSeconds();
    if (now - window_start_ >= 1.0)
    {
        const DemoFrame& frame = *Gpu().Scene();
        const double ms = (now - window_start_) * 1000.0 / static_cast<double>(window_frames_);
        RhiLogV(
            LogVerbosity::Info,
            "renderer_demo: %llu frames, %.3f ms/frame, %u objects drawn in %u draws, %u point lights (%u culled, %u dropped), %u volume draws",
            static_cast<unsigned long long>(window_frames_), ms, frame.GBufferStatistics().drawn_objects,
            frame.GBufferStatistics().draws, frame.Lights().point_count, frame.Lights().point_culled,
            frame.Lights().dropped, frame.PointDraws());
        if (renderer.GetDevice() != nullptr)
        {
            FormatTo(status_line_, sizeof(status_line_), "%.2f ms/frame | %s | %s", ms,
                     renderer.GetDevice()->Adapter().name, renderer.GetDevice()->BackendName());
            const vse::renderer::SceneShadowStats& shadows = frame.Shadows();
            if (shadows.atlas_tiles != 0)
            {
                const usize at = CStrLength(status_line_);
                FormatTo(status_line_ + at, sizeof(status_line_) - at,
                         " | shadow tiles %u: %u drawn, %u kept, %u left out", shadows.atlas_tiles,
                         shadows.atlas_tiles_drawn, shadows.atlas_tiles_kept, shadows.atlas_faces_unused);
            }
            SetOverlay();
        }
        window_start_ = now;
        window_frames_ = 0;
    }
}

bool RendererDemo::OnScreenshot(vse::Span<const byte>, u32, u32)
{
    const DemoFrame& frame = *Gpu().Scene();
    if (!frame.LastGBufferOk())
    {
        RhiLogV(LogVerbosity::Error, "renderer_demo: some objects could not be drawn");
        return false;
    }
    RhiLogV(LogVerbosity::Info, "renderer_demo: wrote %s (%u objects, %u point lights, %u light volume draws)",
            ScreenshotPath(), scene_.ObjectCount(), frame.Lights().point_count, frame.PointDraws());
    return true;
}

void RendererDemo::OnShutdown()
{
    if (Gpu().Scene() != nullptr && Gpu().Scene()->GetRenderer() != nullptr)
    {
        // With `--set renderer.gpu_timings=true`: what each pass of the last measured frame cost on the GPU.
        for (const PassTiming& pass : Gpu().Scene()->GetRenderer()->PassTimings())
        {
            RhiLogV(LogVerbosity::Info, "renderer_demo: pass %-16s %.3f ms", pass.name, pass.milliseconds);
        }
    }
    if (Window() != nullptr && ExitCode() == kExitOk && Frames() >= kMemoryCheckFrames)
    {
        if (rss_at_start_ == 0)
        {
            RhiLogV(LogVerbosity::Warn,
                    "renderer_demo: the memory check did not run (fewer than %ld frames were drawn)",
                    kMemoryCheckStart);
        }
        else
        {
            const long rss_at_end = static_cast<long>(os::ResidentMemoryKiB());
            RhiLogV(
                LogVerbosity::Info,
                "renderer_demo: resident memory %ld KiB at frame %ld, %ld KiB at frame %ld; %lld open handles; %llu resets",
                rss_at_start_, kMemoryCheckStart, rss_at_end, frames_, static_cast<long long>(os::OpenHandleCount()),
                static_cast<unsigned long long>(Gpu().Scene()->GetRenderer()->Stats().resets));
            if (rss_at_end - rss_at_start_ > kMemoryGrowthLimitKiB && options_.script.Length() == 0)
            {  // a script resets devices on purpose: report only
                RhiLogV(LogVerbosity::Error, "renderer_demo: memory grew by %ld KiB over the run",
                        rss_at_end - rss_at_start_);
                Fail();
            }
        }
    }
    Gpu().WaitIdle();
    scene_.Destroy();
}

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

// Maps a layer name to a GBufferLayer value, or -1.
int ParseLayer(const char* name)
{
    static const char* const kNames[] = {"albedo", "normal", "material", "depth", "worldpos", "emissive", "shadows"};
    for (int i = 0; i < 7; ++i)
    {
        if (CStrCompare(name, kNames[i]) == 0)
        {
            return i;
        }
    }
    return -1;
}

const char kUsageFormat[] =
    "usage: %s [--backend wayland|x11|win32|cocoa] [--frames N] [--screenshot out.ppm] [--no-vsync] [--validation]\n"
    "       [--objects N] [--lights N] [--gbuffer albedo|normal|material|depth|worldpos|emissive|shadows]\n"
    "       [--inject-device-loss FRAME] [--inject-oom N] [--gpu ID|INDEX|NAME] [--list-gpus] [--prewarm]\n"
    "       [--script WORDS] [--text STRING] [--origin-offset METRES]\n"
    "  --backend B       display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "  --frames N        stop after N frames (also RENDERER_DEMO_FRAMES=N)\n"
    "  --screenshot P    render offscreen, no window, and write the last frame to P (a binary PPM, 640x360)\n"
    "  --objects N       total objects including 49 ground tiles, 64 to 20000 (default 540)\n"
    "  --lights N        point lights, 0 to 16000 (default 300)\n"
    "  --origin-offset M stand the scene M metres from the world origin on every axis, 0 to 1e12 (default 0)\n"
    "  --gbuffer L       show a G-buffer layer instead of the lit picture\n"
    "  --no-vsync        present without waiting for the display\n"
    "  --validation      enable the validation layer with synchronization validation\n"
    "  --gpu G           the GPU to use: an id from --list-gpus, an index, or part of the name\n"
    "  --list-gpus       print the GPUs and exit\n"
    "  --prewarm         after a device reset rebuild every pipeline at once instead of when it is first used\n"
    "  --text S          the overlay greeting (default \"Hello, world!\"; F11 toggles the overlay); with --screenshot it draws the overlay in the picture\n"
    "  --script W        run steps without a keyboard: frame:N set:key=value reset gpu:next loss crash:segv|abort|assert quit (space separated)\n"
    "  --inject-device-loss F  fault injection: lose the GPU device at frame F (exit code 3)\n"
    "  --inject-oom N    fault injection: fail device-memory allocation number N and every one after it\n";

const os::CommandLineOption kCliOptions[] = {{"no-vsync", false},
                                             {"validation", false},
                                             {"objects", true},
                                             {"lights", true},
                                             {"origin-offset", true},
                                             {"gbuffer", true},
                                             {"inject-device-loss", true},
                                             {"inject-oom", true},
                                             {"gpu", true},
                                             {"prewarm", false},
                                             {"list-gpus", false},
                                             {"script", true},
                                             {"text", true}};

app::ApplicationDesc Desc()
{
    static char usage_text[4096];
    FormatTo(usage_text, sizeof(usage_text), kUsageFormat, "PROGRAM");
    app::ApplicationDesc desc;
    desc.name = "renderer_demo";
    desc.headless_option = false;
    desc.usage = usage_text;
    desc.options = vse::Span<const os::CommandLineOption>(kCliOptions, sizeof(kCliOptions) / sizeof(kCliOptions[0]));
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = kShotWidth;
    desc.screenshot_height = kShotHeight;
    desc.screenshot_frames = 1;
    return desc;
}

bool UsageError()
{
    out::PrintError(kUsageFormat, "renderer_demo");
    return false;
}

bool RendererDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    const char* frames_env = os::GetEnvironment("RENDERER_DEMO_FRAMES");
    StringView given;
    if (frames_env != nullptr && !line.TryGetOption("frames", given))
    {
        const long frames = CStrToLong(frames_env);
        SetFrames(frames > 0 ? static_cast<u64>(frames) : Frames());
    }
    if (line.ArgCount() != 0)
    {
        return UsageError();
    }
    StringView value;
    options_.no_vsync = line.HasFlag("no-vsync");
    options_.validation = line.HasFlag("validation");
    if (line.TryGetOption("objects", value) &&
        (!ParseCount(value.Data(), &options_.objects, 20000) || options_.objects < 64))
    {
        return UsageError();
    }
    if (line.TryGetOption("lights", value) && !ParseCount(value.Data(), &options_.lights, 16000))
    {
        return UsageError();
    }
    if (line.TryGetOption("origin-offset", value))
    {
        const char* text = value.Data();
        const ParseDoubleResult parsed = ParseDoubleExact(text, text + CStrLength(text));
        if (!parsed.ok || parsed.end != text + CStrLength(text) || !(parsed.value >= 0.0) || parsed.value > 1.0e12)
        {
            return UsageError();
        }
        options_.origin_offset = parsed.value;
    }
    if (line.TryGetOption("gbuffer", value))
    {
        options_.gbuffer_layer = ParseLayer(value.Data());
        if (options_.gbuffer_layer < 0)
        {
            return UsageError();
        }
    }
    if (line.TryGetOption("inject-device-loss", value) && !ParseCount(value.Data(), &options_.inject_device_loss))
    {
        return UsageError();
    }
    if (line.TryGetOption("inject-oom", value) && !ParseCount(value.Data(), &options_.inject_oom))
    {
        return UsageError();
    }
    if (line.TryGetOption("gpu", value))
    {
        options_.gpu = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    options_.prewarm = line.HasFlag("prewarm");
    options_.list_gpus = line.HasFlag("list-gpus");
    if (line.TryGetOption("script", value))
    {
        options_.script = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if (line.TryGetOption("text", value))
    {
        options_.text = String<HeapAllocator>(HeapAllocator::Default(), value);
        options_.has_text = true;
    }
    // The flags of this program that are settings: put them into the settings, so --list-settings and --save-settings
    // show them.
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

}  // namespace

// The program's entry point (platform/entry_point.h): ENGINE_WINDOWED_PROGRAM at the end of the file makes it `main` on
// Linux and `wWinMain` (the Windows subsystem, no console window of its own) on Windows.
int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);  // the frame-time line is Info
    RendererDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
