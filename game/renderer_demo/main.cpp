// renderer_demo: the Phase 5 showcase. A few hundred lit objects in eight materials, hundreds of point lights and a
// sun, drawn by the deferred renderer (G-buffer, light volumes, ACES tonemap) into a window (Wayland, X11 or Win32), or
// offscreen. Tab switches between the orbit and fly cameras. See README.md for the options and controls.

#include "lang/scalar.h"
#include "log/output.h"

#include "os/console.h"
#include "cstr/cstr.h"

#include "settings_main.h"
#include "renderer/shared_settings.h"
#include "textures.h"
#include "io/file.h"
#include "io/file_system.h"
#include "debug/program_setup.h"
#include "containers/vector.h"
#include "demo_frame.h"
#include "demo_scene.h"
#include "os/os.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "platform/window_host.h"
#include "renderer/camera.h"
#include "renderer/device_resources.h"
#include "renderer/render_settings.h"
#include "renderer/renderer.h"
#include "rhi/backend_registry.h"
#include "rhi/backends/backends.h"
#include "rhi/adapter.h"
#include "rhi/device_host.h"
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
constexpr int kExitFailure = 1;  // the device, window, swapchain or a frame failed, or memory grew
constexpr int kExitUsage = 2;
constexpr int kExitDeviceLost = 3;  // the GPU device was lost; the demo stopped cleanly

// Memory must not grow by more than this between frame 100 and the last frame of a run of at least kMemoryCheckFrames
// frames.
constexpr long kMemoryCheckStart = 100;
constexpr long kMemoryCheckFrames = 200;
constexpr long kMemoryGrowthLimitKiB = 8 * 1024;

constexpr u32 kShotWidth = 640;
constexpr u32 kShotHeight = 360;

struct Options
{
    long frames = 0;                   // 0: until the window closes
    const char* screenshot = nullptr;  // render offscreen to this PPM and exit
    const char*
        backend = "auto";  // the display backend: auto, wayland, x11 or win32 (the setting platform.window_backend)
    bool no_vsync = false;
    bool validation = false;
    long objects = 540;
    long lights = 300;
    f64 origin_offset = 0.0;  // --origin-offset: the scene stands this many world units from the origin on every axis
    int gbuffer_layer = -1;
    long inject_device_loss = 0;
    long inject_oom = 0;
    const char* gpu = nullptr;     // --gpu: an adapter id, an index or part of a name
    bool list_gpus = false;        // --list-gpus
    bool prewarm = false;          // --prewarm: rebuild every pipeline inside a reset instead of on first use
    const char* script = nullptr;  // --script: the live paths without a keyboard
    const char* text = nullptr;    // --text: the overlay's greeting (default "Hello, world!"); in --screenshot it also
                                   // switches the overlay on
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

    void Update(const os::InputState& input, f32 dt)
    {
        const os::KeyboardState& keys = input.keyboard;
        if (keys.IsDown(os::Key::Tab) && !tab_was_down_)
        {
            fly_ = !fly_;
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

bool WritePpm(const char* path, u32 width, u32 height, const Vector<byte>& rgba)
{
    io::Path file;
    return io::Path::Parse(StringView(path), io::NativePathStyle(), &file) &&
           demo::WritePpm(file, width, height, rgba.Data()).Ok();
}

demo::DemoSettings*
    g_demo_settings = nullptr;  // the settings of this run: the device description, the F keys and the script

DeviceCreateInfo DeviceInfo(const Options& options)
{
    DeviceCreateInfo info;
    g_demo_settings->FillDeviceCreateInfo(&info);  // the backend, the validation layer, the GPU, the pipeline cache and
                                                   // the frames in flight come from the settings
    info.faults.lose_device_at_frame = static_cast<u32>(options.inject_device_loss);
    info.faults.fail_allocations_from = static_cast<u32>(options.inject_oom);
    return info;
}

SceneOptions SceneOptionsFor(const Options& options)
{
    SceneOptions so;
    so.objects = static_cast<u32>(options.objects);
    so.lights = static_cast<u32>(options.lights);
    so.origin_offset = Vec3d(options.origin_offset, options.origin_offset, options.origin_offset);
    so.asset_dir = vse::build_paths::RENDERER_DEMO_ASSET_DIR;
    return so;
}

FrameSetup SetupFor(const Options& options, const SceneOptions& so, Device* device, Swapchain* swapchain)
{
    FrameSetup fs;
    fs.device = device;
    fs.swapchain = swapchain;
    fs.max_objects = so.objects + 16;
    fs.max_lights = so.lights + 2;
    fs.gbuffer_layer = options.gbuffer_layer;
    fs.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
    return fs;
}

// ---- settings
// ----------------------------------------------------------------------------------------------------------

// The rendering settings the flags describe (the demo has no settings file or generic setting option yet; see
// KNOWN-ISSUES.md).
void BuildSettings(const Options& options, RenderSettings* settings)
{
    if (options.no_vsync)
    {
        settings->SetEnum(renderer::settings::kPresentMode, 2);
    }
    if (options.validation)
    {
        settings->SetEnum(renderer::settings::kValidation, 2);
        settings->SetBool(renderer::settings::kSyncValidation, true);
    }
    if (options.gpu != nullptr)
    {
        settings->SetText(renderer::settings::kAdapter, options.gpu);
    }
}

int ListGpus()
{
    DeviceCreateInfo info;                         // headless: the list does not depend on a window
    g_demo_settings->FillDeviceCreateInfo(&info);  // the backend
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

// Renders `frames` frames offscreen (no window) with a fixed camera and time, and saves the last one.
int RunScreenshot(const Options& options, const RenderSettings& settings)
{
    char adapter_buffer[64];
    DeviceCreateInfo device_info;
    MakeDeviceCreateInfo(settings, DeviceInfo(options), adapter_buffer, &device_info);
    DevicePtr device = CreateDevice(device_info);
    if (device == nullptr)
    {
        RhiLogV(LogVerbosity::Error, "renderer_demo: no %s device", demo::BackendLabel(device_info.backend));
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
        DemoFrame frame;
        DemoScene scene;
        const SceneOptions so = SceneOptionsFor(options);
        const FrameSetup fs = SetupFor(options, so, device.Get(), nullptr);
        if (target.IsValid() && frame.Create(fs) &&
            scene.Create(device.Get(), frame.Materials(), frame.Templates(), so))
        {
            if (options.text != nullptr)
            {
                frame.SetOverlay(true, StringView(options.text, CStrLength(options.text)), StringView("screenshot"));
            }
            scene.Animate(0.5f);
            Camera camera = scene.OverviewCamera(static_cast<f32>(kShotWidth) / static_cast<f32>(kShotHeight));
            FitCameraDepthRange(scene.Scene(), &camera, 0.1f);
            FrameTarget ft;
            ft.texture = target;
            ft.width = kShotWidth;
            ft.height = kShotHeight;
            ft.format = Format::RGBA8_SRGB;
            ft.initial = ResourceState::Undefined;
            ft.final_state = ResourceState::CopySrc;
            FrameStatus status = FrameStatus::Ok;
            for (long i = 0; i < (options.frames > 0 ? options.frames : 1) && status == FrameStatus::Ok; ++i)
            {
                frame.SetTime(0.5f, 0.016f);
                status = frame.Render(&scene.Scene(), &camera, &ft);
                ft.initial = ResourceState::CopySrc;  // the next frame starts where this one ended
            }
            Vector<byte> pixels;
            pixels.Resize(static_cast<usize>(kShotWidth) * kShotHeight * 4);
            device->WaitIdle();
            if (status == FrameStatus::DeviceLost || device->DeviceLost())
            {
                RhiLogV(LogVerbosity::Error, "renderer_demo: the GPU device was lost; stopping");
                exit_code = kExitDeviceLost;
            }
            else if (status != FrameStatus::Ok)
            {
                RhiLogV(LogVerbosity::Error, "renderer_demo: a frame failed: %s", frame.LastError());
            }
            else if (!frame.LastGBufferOk())
            {
                RhiLogV(LogVerbosity::Error, "renderer_demo: some objects could not be drawn");
            }
            else if (!device->ReadbackTexture(target, 0, 0, pixels.Data(), pixels.Size(), ResourceState::CopySrc))
            {
                RhiLogV(LogVerbosity::Error, "renderer_demo: could not read the image back");
            }
            else if (!WritePpm(options.screenshot, kShotWidth, kShotHeight, pixels))
            {
                RhiLogV(LogVerbosity::Error, "renderer_demo: could not write %s", options.screenshot);
            }
            else
            {
                RhiLogV(LogVerbosity::Info,
                        "renderer_demo: wrote %s (%u objects, %u point lights, %u light volume draws)",
                        options.screenshot, scene.ObjectCount(), frame.Lights().point_count, frame.PointDraws());
                exit_code = kExitOk;
            }
        }
        else
        {
            RhiLogV(LogVerbosity::Error, "renderer_demo: could not create the target or the scene");
        }
        device->WaitIdle();
    }
    if (target.IsValid())
    {
        device->DestroyTexture(target);
    }
    device.Reset();
    return exit_code;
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

int RunWindow(const Options& options, RenderSettings settings)
{
    os::InputState input;
    os::PlatformWindowHost window_host;
    if (!window_host.Open(os::ParseWindowBackend(StringView(options.backend)), "renderer_demo", 1280, 720, &input))
    {
        RhiLogV(LogVerbosity::Error, "renderer_demo: could not open a window");
        return kExitFailure;
    }
    os::Window* window = window_host.Get();
    DeviceCreateInfo base = DeviceInfo(options);
    base.window = window;
    char adapter_buffer[64];
    DeviceCreateInfo info;
    MakeDeviceCreateInfo(settings, base, adapter_buffer, &info);
    DeviceResources registry;  // destroyed after the host and everything that registered with it
    DeviceHost host;
    host.AddObserver(&registry, 0);
    if (!host.Create(info, MakeSwapchainDesc(settings)))
    {
        RhiLogV(LogVerbosity::Error, "renderer_demo: no %s device can present to this window (%s)",
                demo::BackendLabel(info.backend), host.LastError());
        return kExitFailure;
    }
    int exit_code = kExitOk;
    {
        DemoFrame frame;
        DemoScene scene;
        const SceneOptions so_base = SceneOptionsFor(options);
        SceneOptions so = so_base;
        so.resources = &registry;
        FrameSetup fs = SetupFor(options, so, host.GetDevice(), host.GetSwapchain());
        fs.resources = &registry;
        fs.host = &host;
        fs.create_info = base;
        fs.initial_settings = &settings;
        fs.window = window;
        fs.prewarm_pipelines = options.prewarm;
        if (options.inject_device_loss != 0)
        {
            fs.recovery.max_attempts = 0;  // the injected loss is the terminal kind the tests expect
        }
        if (!frame.Create(fs) || !scene.Create(host.GetDevice(), frame.Materials(), frame.Templates(), so))
        {
            RhiLogV(LogVerbosity::Error, "renderer_demo: could not create the scene");
            host.GetDevice()->WaitIdle();
            exit_code = kExitFailure;
        }
        else
        {
            Renderer& renderer = *frame.GetRenderer();
            struct ResetParts
            {
                DemoFrame* frame;
                DemoScene* scene;
            } parts{&frame, &scene};
            renderer.SetResetCallbacks(
                [](void*, const char* stage)
                {
                    RhiLogV(LogVerbosity::Info,
                            "renderer_demo: changing settings (%s): the window keeps its last picture", stage);
                },
                [](void* user, bool ok)
                {
                    auto* p = static_cast<ResetParts*>(user);
                    Renderer* r = p->frame->GetRenderer();
                    p->scene->Rebind(r->GetDevice());  // also when there is no device: it must not keep the old one
                    if (r->GetDevice() != nullptr)
                    {
                        p->frame->Rebind(r->GetDevice(), r->GetSwapchain());
                    }
                    if (!ok)
                    {
                        RhiLogV(LogVerbosity::Warn,
                                "renderer_demo: the change did not work; the previous settings are back");
                    }
                },
                &parts);

            Script script;
            if (options.script != nullptr)
            {
                script.Parse(options.script);
            }
            RhiLogV(
                LogVerbosity::Info,
                "renderer_demo keys: F1 vsync, F2 validation, F3 next GPU, F4 render scale, F5 fullscreen, F6 swapchain format, F7 shader quality, F9 force reset, F10 lose the device, F11 text overlay");
            bool previous_keys[11] = {};
            bool overlay_on = true;
            char status_line[384] = {};
            auto set_overlay = [&]
            {
                const char* greeting = options.text != nullptr ? options.text : "Hello, world!";
                frame.SetOverlay(overlay_on, StringView(greeting, CStrLength(greeting)),
                                 StringView(status_line, CStrLength(status_line)));
            };
            set_overlay();
            bool measure_next_frame = false;
            double measure_start = 0.0;

            CameraController controller(scene);
            const double start = NowSeconds();
            double window_start = start;
            double previous = start;
            u64 window_frames = 0;
            long frames = 0;
            long rss_at_start = 0;
            bool quit = false;
            auto apply = [&](const char* what, const RenderSettings& wanted)
            {
                const double t = NowSeconds();
                // Through the settings system: the change is validated, layered (and so saved by --save-settings style
                // code), announced, and the renderer applies it with the cheapest sufficient action; a failure rolls
                // the setting back.
                Vector<vse::settings::ChangeRequest> requests;
                renderer::RenderSettingsToChanges(wanted, g_demo_settings->GetRegistry(), &requests);
                g_demo_settings->Get().SetCapabilityCheck(&renderer::RendererCapability, &renderer);
                const vse::settings::SetResult set = g_demo_settings->Get().Apply(
                    requests.Data(), requests.Size(), &renderer::ApplySharedChange, &renderer);
                if (set.error == vse::settings::SetError::ApplyFailed)
                {  // the renderer was asked and said no; the setting is rolled back
                    LogApply(what, renderer.LastApply());
                    return;
                }
                if (!set.Ok())
                {  // refused before the renderer was asked (a missing capability, a value outside the range): say why,
                   // change nothing
                    RhiLogV(LogVerbosity::Warn,
                            "renderer_demo: %s: the settings system refused the change (error %d, value %s)", what,
                            static_cast<int>(set.error), vse::settings::ValueErrorName(set.value));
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
                    measure_next_frame = true;
                    measure_start = t;
                }
            };
            bool stop = false;  // set by a frame that failed or lost the device for good; the run ends after it
            // One frame with the scene and the camera as they are. The loop below calls it, and so does the window
            // while Windows holds the thread in its own loop (the user dragging the window's frame), so the picture
            // follows the size while the frame is dragged.
            auto draw = [&]()
            {
                if (stop || (options.frames > 0 && frames >= options.frames))
                {
                    return;  // (the window's loop may call again after the run ended)
                }
                const double now_time = NowSeconds();
                const f32 dt = static_cast<f32>(now_time - previous < 0.1 ? now_time - previous : 0.1);
                previous = now_time;
                controller.Update(input, dt);
                const f32 seconds = static_cast<f32>(now_time - start);
                scene.Animate(seconds);
                rhi::Swapchain* swapchain = renderer.GetSwapchain();
                const f32 aspect = swapchain != nullptr && swapchain->Height() > 0
                                       ? static_cast<f32>(swapchain->Width()) / static_cast<f32>(swapchain->Height())
                                       : 1.0f;
                Camera camera = controller.Get(aspect);
                FitCameraDepthRange(scene.Scene(), &camera, 0.1f);
                frame.SetTime(seconds, dt);
                frame.SetOverlayScale(window->ContentScale());  // the display's scale, which changes when the window
                                                                // moves to another monitor
                const FrameStatus status = frame.Render(&scene.Scene(), &camera, nullptr);
                if (status == FrameStatus::DeviceLost)
                {
                    if (renderer.IsBroken() || options.inject_device_loss != 0)
                    {
                        RhiLogV(LogVerbosity::Error, "renderer_demo: the GPU device was lost; stopping");
                        exit_code = kExitDeviceLost;
                        stop = true;
                        return;
                    }
                    RhiLogV(LogVerbosity::Warn, "renderer_demo: the GPU device was lost; recovering");
                    ++frames;
                    return;
                }
                if (status == FrameStatus::Failed)
                {
                    RhiLogV(LogVerbosity::Error, "renderer_demo: a frame failed: %s", frame.LastError());
                    exit_code = kExitFailure;
                    stop = true;
                    return;
                }
                if (status == FrameStatus::Skipped)
                {  // minimized or recovering: wait without spinning; it still counts toward --frames
                    ++frames;
                    os::SleepNanos(10 * 1000 * 1000);
                    return;
                }
                if (measure_next_frame)
                {
                    RhiLogV(LogVerbosity::Info,
                            "renderer_demo: first good frame %.2f ms after the change was asked for",
                            (NowSeconds() - measure_start) * 1000.0);
                    measure_next_frame = false;
                }
                ++frames;
                ++window_frames;
                if (rss_at_start == 0 && frames >= kMemoryCheckStart)
                {
                    rss_at_start = static_cast<long>(os::ResidentMemoryKiB());
                }
                const double now = NowSeconds();
                if (now - window_start >= 1.0)
                {
                    RhiLogV(
                        LogVerbosity::Info,
                        "renderer_demo: %llu frames, %.3f ms/frame, %u objects drawn in %u draws, %u point lights (%u culled, %u dropped), %u volume draws",
                        static_cast<unsigned long long>(window_frames),
                        (now - window_start) * 1000.0 / static_cast<double>(window_frames),
                        frame.GBufferStatistics().drawn_objects, frame.GBufferStatistics().draws,
                        frame.Lights().point_count, frame.Lights().point_culled, frame.Lights().dropped,
                        frame.PointDraws());
                    if (renderer.GetDevice() != nullptr)
                    {
                        FormatTo(status_line, sizeof(status_line), "%.2f ms/frame | %s | %s",
                                 (now - window_start) * 1000.0 / static_cast<double>(window_frames),
                                 renderer.GetDevice()->Adapter().name, renderer.GetDevice()->BackendName());
                        set_overlay();
                    }
                    window_start = now;
                    window_frames = 0;
                }
            };
            using Draw = decltype(draw);
            window->SetModalLoopCallback(
                [](void* user)
                {
                    Draw& frame_once = *static_cast<Draw*>(user);
                    frame_once();
                },
                &draw);
            while (!quit && !stop && !window->ShouldClose() && (options.frames <= 0 || frames < options.frames))
            {
                input.BeginFrame();
                window->PumpEvents();  // may draw frames itself (above), and so end the run
                if (stop)
                {
                    break;
                }
                // Script words that are due.
                while (script.next < script.count && frames >= script.wait_until)
                {
                    const char* word = script.words[script.next++];
                    if (CStrCompareN(word, "frame:", 6) == 0)
                    {
                        script.wait_until = CStrToLong(word + 6);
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
                                    apply(word, wanted);
                                    applied = true;
                                }
                            }
                        }
                        if (!applied)
                        {
                            RhiLogV(LogVerbosity::Error, "renderer_demo: script: bad setting '%s' (use set:key=value)",
                                    word + 4);
                        }
                    }
                    else if (CStrCompare(word, "reset") == 0)
                    {
                        const double t = NowSeconds();
                        const ApplyResult r = renderer.ForceDeviceReset();
                        LogApply("reset", r);
                        if (r.ok)
                        {
                            measure_next_frame = true;
                            measure_start = t;
                        }
                    }
                    else if (CStrCompare(word, "gpu:next") == 0)
                    {
                        char id[64];
                        if (renderer.GetDevice() == nullptr)
                        {
                            RhiLogV(LogVerbosity::Warn,
                                    "renderer_demo: script: gpu:next skipped (no device right now)");
                        }
                        else if (NextAdapterId(*renderer.GetDevice(), id, sizeof(id)))
                        {
                            RenderSettings wanted = renderer.Settings();
                            wanted.SetText(renderer::settings::kAdapter, id);
                            apply("gpu:next", wanted);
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
                        overlay_on = !overlay_on;
                        set_overlay();
                        RhiLogV(LogVerbosity::Info, "renderer_demo: the text overlay is %s", overlay_on ? "on" : "off");
                    }
                    else if (CStrCompare(word, "quit") == 0)
                    {
                        quit = true;
                    }
                    else
                    {
                        RhiLogV(LogVerbosity::Error, "renderer_demo: script: unknown word '%s'", word);
                    }
                }
                // The live keys: one action per press.
                const os::Key function_keys[] = {os::Key::F1, os::Key::F2,  os::Key::F3, os::Key::F4,
                                                 os::Key::F5, os::Key::F6,  os::Key::F7, os::Key::F8,
                                                 os::Key::F9, os::Key::F10, os::Key::F11};
                if (options.script == nullptr)
                {
                    for (int k = 0; k < 11; ++k)
                    {
                        const bool down = input.keyboard.IsDown(function_keys[k]);
                        if (down && !previous_keys[k])
                        {
                            RenderSettings wanted = renderer.Settings();
                            char id[64];
                            switch (k)
                            {
                            case 0:
                                wanted.SetEnum(renderer::settings::kPresentMode,
                                               wanted.GetEnum(renderer::settings::kPresentMode) == 0 ? 2 : 0);
                                apply("F1 vsync", wanted);
                                break;
                            case 1:
                                wanted.SetEnum(renderer::settings::kValidation,
                                               wanted.GetEnum(renderer::settings::kValidation) == 2 ? 1 : 2);
                                wanted.SetBool(renderer::settings::kSyncValidation,
                                               wanted.GetEnum(renderer::settings::kValidation) == 2);
                                apply("F2 validation", wanted);
                                break;
                            case 2:
                                if (renderer.GetDevice() != nullptr &&
                                    NextAdapterId(*renderer.GetDevice(), id, sizeof(id)))
                                {
                                    wanted.SetText(renderer::settings::kAdapter, id);
                                    apply("F3 next GPU", wanted);
                                }
                                break;
                            case 3:
                                wanted.SetFloat(renderer::settings::kRenderScale,
                                                wanted.GetFloat(renderer::settings::kRenderScale) >= 2.0f
                                                    ? 0.5f
                                                    : wanted.GetFloat(renderer::settings::kRenderScale) * 2.0f);
                                apply("F4 render scale", wanted);
                                break;
                            case 4:
                                wanted.SetBool(renderer::settings::kFullscreen,
                                               !wanted.GetBool(renderer::settings::kFullscreen));
                                apply("F5 fullscreen", wanted);
                                break;
                            case 5:
                                CycleEnum(&wanted, renderer::settings::kSwapchainFormat);
                                apply("F6 swapchain format", wanted);
                                break;
                            case 6:
                                CycleEnum(&wanted, renderer::settings::kShaderQuality);
                                apply("F7 shader quality", wanted);
                                break;
                            case 8:
                            {
                                const double t = NowSeconds();
                                const ApplyResult r = renderer.ForceDeviceReset();
                                LogApply("F9 force reset", r);
                                if (r.ok)
                                {
                                    measure_next_frame = true;
                                    measure_start = t;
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
                                overlay_on = !overlay_on;
                                set_overlay();
                                RhiLogV(LogVerbosity::Info, "renderer_demo: the text overlay is %s",
                                        overlay_on ? "on" : "off");
                                break;
                            default: break;
                            }
                        }
                        previous_keys[k] = down;
                    }
                }
                draw();
            }
            window->SetModalLoopCallback(nullptr, nullptr);  // `draw` ends with this scope
            if (exit_code == kExitOk && options.frames >= kMemoryCheckFrames && rss_at_start == 0)
            {
                RhiLogV(LogVerbosity::Warn,
                        "renderer_demo: the memory check did not run (fewer than %ld frames were drawn)",
                        kMemoryCheckStart);
            }
            if (exit_code == kExitOk && options.frames >= kMemoryCheckFrames && rss_at_start > 0)
            {
                const long rss_at_end = static_cast<long>(os::ResidentMemoryKiB());
                RhiLogV(
                    LogVerbosity::Info,
                    "renderer_demo: resident memory %ld KiB at frame %ld, %ld KiB at frame %ld; %lld open handles; %llu resets",
                    rss_at_start, kMemoryCheckStart, rss_at_end, frames, static_cast<long long>(os::OpenHandleCount()),
                    static_cast<unsigned long long>(renderer.Stats().resets));
                if (rss_at_end - rss_at_start > kMemoryGrowthLimitKiB && options.script == nullptr)
                {  // a script resets devices on purpose: report only
                    RhiLogV(LogVerbosity::Error, "renderer_demo: memory grew by %ld KiB over the run",
                            rss_at_end - rss_at_start);
                    exit_code = kExitFailure;
                }
            }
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
    static const char* const kNames[] = {"albedo", "normal", "material", "depth", "worldpos", "emissive"};
    for (int i = 0; i < 6; ++i)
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
    "       [--objects N] [--lights N] [--gbuffer albedo|normal|material|depth|worldpos|emissive]\n"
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

// The program's entry point (platform/entry_point.h): ENGINE_WINDOWED_PROGRAM at the end of the file makes it `main` on
// Linux and `wWinMain` (the Windows subsystem, no console window of its own) on Windows.
int EngineMain(int argc, char** argv)
{
    ::vse::rhi::RegisterCompiledBackends();  // before any device: the backends this build has
    const vse::debug::ProgramDebugSetup debug_setup = vse::debug::StartProgramDebugging(argc, argv);
    vse::debug::RunCrashTest(
        debug_setup.crash_test);              // --crash-test=segv|abort|assert|ensure, before any window or device
    LogRhi.SetVerbosity(LogVerbosity::Info);  // the frame-time line is Info
    demo::DemoSettings demo_settings;
    char usage_text[4096];
    const os::CommandLine<HeapAllocator> native(HeapAllocator::Default(), argc, argv);
    FormatTo(usage_text, sizeof(usage_text), kUsageFormat, native.ProgramName().Data());
    if (!demo_settings.Begin("renderer_demo", usage_text, argc, argv))
    {
        return kExitUsage;
    }
    g_demo_settings = &demo_settings;
    // What the settings system did not take: --set, --settings, --gpu, --backend, ... are handled there.
    static const os::CommandLineOption kCliOptions[] = {{"frames", true},
                                                        {"screenshot", true},
                                                        {"backend", true},
                                                        {"no-vsync", false},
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
                                                        {"text", true},
                                                        {"help", false},
                                                        {"-h", false},
                                                        vse::debug::kCrashHandlerOption,
                                                        vse::debug::kCrashTestOption};
    const os::CommandLine<HeapAllocator> line(HeapAllocator::Default(), demo_settings.RestCount(),
                                              demo_settings.RestArgs(),
                                              vse::Span<const os::CommandLineOption>(kCliOptions, 20));
    const char* program = line.ProgramName().Data();
    Options options;
    const char* frames_env = os::GetEnvironment("RENDERER_DEMO_FRAMES");
    options.frames = frames_env != nullptr ? CStrToLong(frames_env) : 0;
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
    if (line.TryGetOption("frames", value) && !ParseCount(value.Data(), &options.frames))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("screenshot", value))
    {
        options.screenshot = value.Data();
    }
    if (line.TryGetOption("backend", value))
    {
        options.backend = value.Data();
    }
    options.no_vsync = line.HasFlag("no-vsync");
    options.validation = line.HasFlag("validation");
    if (line.TryGetOption("objects", value) &&
        (!ParseCount(value.Data(), &options.objects, 20000) || options.objects < 64))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("lights", value) && !ParseCount(value.Data(), &options.lights, 16000))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("origin-offset", value))
    {
        const char* text = value.Data();
        const ParseDoubleResult parsed = ParseDoubleExact(text, text + CStrLength(text));
        if (!parsed.ok || parsed.end != text + CStrLength(text) || !(parsed.value >= 0.0) || parsed.value > 1.0e12)
        {
            return Usage(program, kExitUsage);
        }
        options.origin_offset = parsed.value;
    }
    if (line.TryGetOption("gbuffer", value))
    {
        options.gbuffer_layer = ParseLayer(value.Data());
        if (options.gbuffer_layer < 0)
        {
            return Usage(program, kExitUsage);
        }
    }
    if (line.TryGetOption("inject-device-loss", value) && !ParseCount(value.Data(), &options.inject_device_loss))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("inject-oom", value) && !ParseCount(value.Data(), &options.inject_oom))
    {
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("gpu", value))
    {
        options.gpu = value.Data();
    }
    options.prewarm = line.HasFlag("prewarm");
    options.list_gpus = line.HasFlag("list-gpus");
    if (line.TryGetOption("script", value))
    {
        options.script = value.Data();
    }
    if (line.TryGetOption("text", value))
    {
        options.text = value.Data();
    }
    // The flags of this program that are settings: put them into the settings, so --list-settings and --save-settings
    // show them.
    if (options.no_vsync)
    {
        demo_settings.SetLegacy("renderer.present_mode", "immediate", "--no-vsync");
    }
    if (options.validation)
    {
        demo_settings.SetLegacy("renderer.validation", "on", "--validation");
        demo_settings.SetLegacy("renderer.sync_validation", "true", "--validation");
    }
    {
        const int code = demo_settings.Finish();
        if (code >= 0)
        {
            return code;
        }
    }
    // And what the settings say (a file, --set, the environment) is what the program does.
    static demo::DemoSettings::Effective effective;
    effective = demo_settings.ReadEffective();
    if (effective.gpu[0] != '\0')
    {
        options.gpu = effective.gpu;
    }
    options.no_vsync = effective.immediate;
    options.validation = effective.validation;
    options.backend = effective.window_backend;  // --backend, ENGINE_WINDOW_BACKEND or a file, through the settings
    if (options.list_gpus)
    {
        return ListGpus();
    }
    RenderSettings settings = renderer::RenderSettingsFromSnapshot(demo_settings.GetRegistry(),
                                                                   *demo_settings.Get().Snapshot());
    BuildSettings(options, &settings);
    if (options.screenshot != nullptr)
    {
        return RunScreenshot(options, settings);
    }
    return RunWindow(options, settings);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
