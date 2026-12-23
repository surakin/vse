// model_viewer: shows a glTF or GLB file in a window. The model is imported in memory, its default scene spawned and
// framed; a skinned model plays its first clip. Left-drag orbits, the wheel zooms, right- or middle-drag strafes, the
// keys strafe too (W/A/S/D, Q/E), F frames the model again, Space pauses the clip, N plays the next one, F1 hides the
// overlay. `--screenshot out.ppm` draws offscreen instead. See README.md.

#include "lang/scalar.h"
#include "app/application.h"
#include "asset_import/gltf_import.h"
#include "containers/array.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "cstr/number.h"
#include "io/file.h"
#include "io/file_system.h"
#include "log/output.h"
#include "orbit_camera.h"
#include "os/command_line.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "string/string.h"
#include "viewer_scene.h"
#include "build_paths.h"

using namespace vse;
using renderer::Camera;
using renderer::DeviceResources;
using renderer::SceneFrame;
using renderer::SceneFrameSetup;
using rhi::LogRhi;
using rhi::RhiLogV;

namespace
{

constexpr u32 kShotWidth = 960;
constexpr u32 kShotHeight = 540;
constexpr f32 kStep = 1.0f / 60.0f;
constexpr f32 kOrbitPerPixel = 0.008f;  // radians of orbit per pixel of mouse drag

struct Options
{
    String<HeapAllocator> file{HeapAllocator::Default()};
    long clip = 0;
    bool animate = true;
    String<HeapAllocator> level{HeapAllocator::Default()};  // a level of a pak; empty: a model file
    bool has_view = false;
    f64 view[6] = {};  // yaw and pitch in degrees, distance, target
};

bool ReadFile(const io::Path& path, u64 max_bytes, Vector<u8>* out)
{
    io::FilePtr in;
    if (io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &in).Failed())
    {
        return false;
    }
    return io::ReadAll(*in, out, max_bytes).Ok();
}

// Reads the files a `.gltf` names (buffers, images) from its folder.
class DirectorySource final : public asset::GltfSource
{
public:
    explicit DirectorySource(const io::Path& directory) : directory_(directory) {}
    asset::Status Read(StringView name, u64 max_bytes, Vector<byte>* out) override
    {
        io::Path relative;
        io::Path full;
        Vector<u8> bytes;
        if (!io::Path::Parse(name, io::NativePathStyle(), &relative) || !directory_.TryJoin(relative, &full) ||
            !ReadFile(full, max_bytes, &bytes))
        {
            return asset::Status::Make(asset::ErrorCode::NotFound, "the file cannot be read");
        }
        *out = static_cast<Vector<byte>&&>(bytes);
        return asset::Status::Success();
    }

private:
    io::Path directory_;
};

// The model file and the folder it names its other files from, read before any device exists.
struct ModelFile
{
    Vector<u8> bytes;
    io::Path path;
    UniquePtr<DirectorySource> source;
    String<HeapAllocator> name{HeapAllocator::Default()};  // the file name, for the overlay
};

bool OpenModel(const String<HeapAllocator>& file, ModelFile* model)
{
    if (!io::Path::Parse(file.View(), io::NativePathStyle(), &model->path))
    {
        out::PrintError("model_viewer: %s is not a path\n", file.CStr());
        return false;
    }
    if (!ReadFile(model->path, asset::ImportLimits().max_file_bytes, &model->bytes))
    {
        out::PrintError("model_viewer: %s cannot be read\n", file.CStr());
        return false;
    }
    model->source = MakeUnique<DirectorySource>(model->path.Parent());
    model->name = String<HeapAllocator>(HeapAllocator::Default(), model->path.FileName());
    return true;
}

void OverlayText(const ModelFile& model, const model_viewer::ViewerScene& scene, String<HeapAllocator>* greeting,
                 String<HeapAllocator>* status)
{
    *greeting = String<HeapAllocator>(HeapAllocator::Default(), model.name.View());
    Array<char, 256> line;
    FormatTo(line.Data(), line.Size(), "%u meshes, %u materials, %u objects drawn, %u triangles\n",
             scene.Report().meshes, scene.Report().materials, scene.ObjectCount(), scene.Triangles());
    *status = String<HeapAllocator>(HeapAllocator::Default(), StringView(line.Data()));
    if (scene.CurrentClip() < scene.Clips().Size())
    {
        FormatTo(line.Data(), line.Size(), "clip %zu of %zu: %s%s\n", static_cast<size_t>(scene.CurrentClip() + 1),
                 static_cast<size_t>(scene.Clips().Size()), scene.Clips()[scene.CurrentClip()].name.CStr(),
                 scene.Paused() ? " (paused)" : "");
    }
    else
    {
        FormatTo(line.Data(), line.Size(), "%s\n", scene.Clips().Empty() ? "no animation" : "animation off");
    }
    status->Append(StringView(line.Data()));
    status->Append(StringView("drag: orbit, wheel: zoom, right/middle drag or W/A/S/D Q/E: strafe, F: frame, "
                              "Space: pause, N: next clip, F1: overlay"));
}

// `YAW,PITCH,DISTANCE,X,Y,Z`.
bool ParseView(StringView text, f64 (&out)[6])
{
    const char* at = text.Data();
    const char* end = at + text.Length();
    for (u32 i = 0; i < 6; ++i)
    {
        const ParseDoubleResult number = ParseDoubleExact(at, end);
        if (!number.ok || !IsFinite(number.value))
        {
            return false;
        }
        out[i] = number.value;
        at = number.end;
        if (i < 5 && (at == end || *at++ != ','))
        {
            return false;
        }
    }
    return at == end;
}

bool ParseCount(StringView text, long max, long* out)
{
    char* end = nullptr;
    const long value = CStrToLong(text.Data(), &end, 10);
    if (end == text.Data() || *end != '\0' || value < 0 || value > max)
    {
        return false;
    }
    *out = value;
    return true;
}

const char kUsage[] =
    "usage: model_viewer FILE.glb|FILE.gltf [--frames N] [--screenshot out.ppm] [--clip N] [--no-animation]\n"
    "          [--level PATH] [--view YAW,PITCH,DISTANCE,X,Y,Z]\n"
    "          [--backend wayland|x11|win32|cocoa]\n"
    "  FILE            the model: a .glb, or a .gltf with its buffers and images beside it\n"
    "                  or a .pak, with --level naming a level in it\n"
    "  --level PATH    the pak's level to show (/levels/station)\n"
    "  --view V        look at X,Y,Z from DISTANCE away, turned YAW and raised PITCH degrees\n"
    "  --frames N      stop after N frames (--screenshot: 120)\n"
    "  --screenshot P  draw offscreen, no window, and write the last frame to P (a binary PPM)\n"
    "  --clip N        play the file's clip N first (0: the first)\n"
    "  --no-animation  show a skinned model in its rest pose\n"
    "  --backend B     display backend (default: automatic; same as ENGINE_WINDOW_BACKEND)\n"
    "Mouse: left-drag orbits, the wheel zooms, right- or middle-drag strafes.\n"
    "Keys: W/A/S/D and Q/E strafe, F frames the model, Space pauses the clip, N plays the next, F1 hides the overlay,\n"
    "Escape quits.\n";

const os::CommandLineOption kOptions[] = {{"clip", true}, {"no-animation", false}, {"level", true}, {"view", true}};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "model_viewer";
    desc.headless_option = false;
    desc.usage = kUsage;
    desc.options = vse::Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0]));
    desc.fixed_tick_rate = true;  // a screenshot plays its clip kStep a tick
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = kShotWidth;
    desc.screenshot_height = kShotHeight;
    desc.screenshot_frames = 120;
    return desc;
}

// The clip is presentation, not simulation: in a window it follows the frames, so it is as smooth as the display; a
// screenshot plays it in ticks, so the picture is the same each run.
class ModelViewer final : public app::Application
{
public:
    ModelViewer() : app::Application(Desc()) {}

protected:
    jobs::Scheduler::Config OnSchedulerConfig() override
    {
        jobs::Scheduler::Config config;
        config.pin = false;  // a viewer shares the machine
        return config;
    }
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    bool OnCommandOnly(i32* exit_code) override;
    void OnSceneSetup(SceneFrameSetup& setup) override;
    bool OnStart() override;
    void OnDeviceReset(rhi::Device* device) override { scene_.Rebind(device); }  // also null
    void OnInput(const app::Input& input) override;
    void OnTick(const loop::TickInfo& tick, const app::Input& input) override;
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(vse::Span<const byte> rgba, u32 width, u32 height) override;
    void OnShutdown() override;

private:
    Options options_;
    ModelFile model_;  // outlives the scene, which reads the model's other files through it
    model_viewer::ViewerScene scene_;
    model_viewer::OrbitCamera camera_;
    f64 mouse_x_ = 0.0;
    f64 mouse_y_ = 0.0;
    f64 seconds_ = 0.0;  // since the window opened
    f32 delta_ = 0.0f;
    long frames_ = 0;
    bool overlay_on_ = true;
    bool started_ = false;
};

bool ModelViewer::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 1)
    {
        out::PrintError("model_viewer: %s\n",
                        line.ArgCount() == 0 ? "no model file given" : "only one model file at a time");
        return false;
    }
    options_.file = String<HeapAllocator>(HeapAllocator::Default(), line.Arg(0));
    StringView value;
    if (line.TryGetOption("clip", value) && !ParseCount(value, 100000, &options_.clip))
    {
        out::PrintError("model_viewer: a number is out of range\n");
        return false;
    }
    options_.animate = !line.HasFlag("no-animation");
    if (line.TryGetOption("level", value))
    {
        options_.level = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if (line.TryGetOption("view", value))
    {
        if (!ParseView(value, options_.view))
        {
            out::PrintError("model_viewer: --view takes six numbers\n");
            return false;
        }
        options_.has_view = true;
    }
    return true;
}

bool ModelViewer::OnCommandOnly(i32* exit_code)
{
    if (options_.level.View().Length() != 0)
    {
        model_.name = String<HeapAllocator>(HeapAllocator::Default(), options_.level.View());
    }
    else if (!OpenModel(options_.file, &model_))  // before any window or device
    {
        *exit_code = kExitFailure;
        return true;
    }
    Array<char, 300> title;
    FormatTo(title.Data(), title.Size(), "model_viewer: %s", model_.name.CStr());
    SetWindowTitle(StringView(title.Data()));
    return false;
}

void ModelViewer::OnSceneSetup(SceneFrameSetup& setup)
{
    setup.max_objects = 65536;
    setup.max_lights = 64;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
}

bool ModelViewer::OnStart()
{
    model_viewer::ViewerOptions so;
    so.file = ByteSpan(reinterpret_cast<const byte*>(model_.bytes.Data()), model_.bytes.Size());
    if (options_.level.View().Length() != 0)
    {
        so.pak = String<HeapAllocator>(HeapAllocator::Default(), options_.file.View());
        so.level = String<HeapAllocator>(HeapAllocator::Default(), options_.level.View());
    }
    so.source = model_.source.Get();
    so.clip = static_cast<u32>(options_.clip);
    so.animate = options_.animate;
    so.resources = &Gpu().Resources();
    SceneFrame& frame = *Gpu().Scene();
    if (!scene_.Create(Gpu().Device(), frame.Materials(), frame.Templates(), so))
    {
        out::PrintError("model_viewer: %s: %s\n", options_.file.CStr(), scene_.Error());
        return false;
    }
    scene_.Update(0.0f, Screenshot() ? nullptr : &Jobs());
    camera_.Frame(scene_.Bounds(), Gpu().AspectRatio());
    if (options_.level.View().Length() != 0)
    {
        camera_.SetPace(6.0f, 0.5f);  // a brisk walk
    }
    if (options_.has_view)
    {
        const f64* v = options_.view;
        camera_.Place(Vec3(static_cast<f32>(v[3]), static_cast<f32>(v[4]), static_cast<f32>(v[5])),
                      static_cast<f32>(v[0]) * kPi / 180.0f, static_cast<f32>(v[1]) * kPi / 180.0f,
                      static_cast<f32>(v[2]));
    }
    if (Window() != nullptr)
    {
        frame.SetOverlayScale(Window()->ContentScale());
        RhiLogV(LogVerbosity::Info, "model_viewer: %s: %u meshes, %u objects, %u triangles, %zu clips",
                model_.name.CStr(), scene_.Report().meshes, scene_.ObjectCount(), scene_.Triangles(),
                static_cast<size_t>(scene_.Clips().Size()));
    }
    started_ = true;
    return true;
}

void ModelViewer::OnInput(const app::Input& input)
{
    if (Window() == nullptr)
    {
        return;
    }
    if (input.edges.Pressed(os::Key::F))
    {
        camera_.Frame(scene_.Bounds(), Gpu().AspectRatio());
        Gpu().Scene()->CutHistory();  // the camera jumped
    }
    if (input.edges.Pressed(os::Key::Space))
    {
        scene_.SetPaused(!scene_.Paused());
    }
    if (input.edges.Pressed(os::Key::N))
    {
        scene_.NextClip();
    }
    if (input.edges.Pressed(os::Key::F1))
    {
        overlay_on_ = !overlay_on_;
    }
    if (input.edges.Pressed(os::Key::Escape))
    {
        Quit(0);
    }
}

void ModelViewer::OnTick(const loop::TickInfo&, const app::Input&)
{
    if (Screenshot())
    {
        scene_.Update(kStep, nullptr);
        if (!options_.has_view)
        {
            camera_.Orbit(0.004f, 0.0f);  // a slow turn, so the frames differ
        }
    }
}

void ModelViewer::OnFrame(f64 seconds)
{
    if (Window() == nullptr || Screenshot())
    {
        return;
    }
    const os::InputState& input = InputNow();
    delta_ = static_cast<f32>(seconds < 0.1 ? seconds : 0.1);
    seconds_ += static_cast<f64>(delta_);
    // The mouse: drag to orbit or pan, the wheel to zoom.
    const f32 dx = static_cast<f32>(input.mouse_x - mouse_x_);
    const f32 dy = static_cast<f32>(input.mouse_y - mouse_y_);
    mouse_x_ = input.mouse_x;
    mouse_y_ = input.mouse_y;
    const rhi::Swapchain* swapchain = Gpu().Swapchain();
    const f32 height = swapchain != nullptr ? static_cast<f32>(swapchain->Height()) : 720.0f;
    if (input.IsMouseDown(os::kMouseLeft))
    {
        camera_.Orbit(dx * kOrbitPerPixel, dy * kOrbitPerPixel);
    }
    else if (input.IsMouseDown(os::kMouseRight) || input.IsMouseDown(os::kMouseMiddle))
    {
        camera_.Pan(dx, dy, height);
    }
    if (input.scroll_dy != 0.0)
    {
        // Positive is scrolling down (toward the user): that zooms out. 10 units a notch on every platform.
        camera_.Zoom(static_cast<f32>(-input.scroll_dy / 10.0));
    }
    const auto axis = [&](os::Key minus, os::Key plus)
    { return (input.keyboard.IsDown(plus) ? 1.0f : 0.0f) - (input.keyboard.IsDown(minus) ? 1.0f : 0.0f); };
    camera_.Strafe(axis(os::Key::A, os::Key::D), axis(os::Key::Q, os::Key::E), axis(os::Key::S, os::Key::W), delta_);
    scene_.Update(delta_, &Jobs());
}

void ModelViewer::OnRender(f32)
{
    SceneFrame& frame = *Gpu().Scene();
    String<HeapAllocator> greeting(HeapAllocator::Default());
    String<HeapAllocator> text(HeapAllocator::Default());
    OverlayText(model_, scene_, &greeting, &text);
    frame.SetOverlay(overlay_on_, greeting.View(), text.View());
    const Camera view = camera_.View(Gpu().AspectRatio());
    if (Screenshot())
    {
        const u64 ticks = Clock().Ticks();
        DrawAt(scene_.Scene(), view, static_cast<f32>(ticks > 0 ? ticks - 1 : 0) * kStep, kStep);
        return;
    }
    if (DrawAt(scene_.Scene(), view, static_cast<f32>(seconds_), delta_) != renderer::FrameStatus::Failed &&
        !Quitting())
    {
        ++frames_;
    }
}

bool ModelViewer::OnScreenshot(vse::Span<const byte>, u32, u32)
{
    RhiLogV(LogVerbosity::Info,
            "model_viewer: wrote %s (%u meshes, %u objects drawn, %u triangles, %zu clips, %u skinned)",
            ScreenshotPath(), scene_.Report().meshes, scene_.ObjectCount(), scene_.Triangles(),
            static_cast<size_t>(scene_.Clips().Size()), scene_.SkinnedEntities());
    return true;
}

void ModelViewer::OnShutdown()
{
    if (Window() != nullptr && started_ && ExitCode() == 0)
    {
        RhiLogV(LogVerbosity::Info, "model_viewer: showed %s for %ld frames", model_.name.CStr(), frames_);
    }
    Gpu().WaitIdle();
    scene_.Destroy();
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);
    ModelViewer viewer;
    return viewer.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
