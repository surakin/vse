// particles_demo: a night scene that uses the particle system's features: a campfire (emissive flames, lit smoke,
// stretched embers that leave ash), sparks where a ball hits the floor (--impact), rain with splashes on the ground and
// on a mound (a physics height field), and a glowing orb with a ribbon. Both simulators run it.
//
//   particles_demo [--frames N] [--backend B] [--simulation auto|gpu|cpu] [--impact]      a window
//   particles_demo --screenshot out.ppm [--frames N] ...                                  draws offscreen
//   particles_demo --headless [--steps N] [--threads N] [--simulation cpu|gpu] [--impact]  no window, prints counts
//
// Keys: S switches the simulator, D shows the overdraw view, F1 hides the overlay, Escape quits.

#include "containers/array.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "cstr/number.h"
#include "debug/program_setup.h"
#include "demo_gpu.h"
#include "demo_world.h"
#include "io/file.h"
#include "io/path.h"
#include "jobs/scheduler.h"
#include "lang/limits.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "os/command_line.h"
#include "os/os.h"
#include "particles/particle_debug.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "platform/window_host.h"
#include "renderer/device_resources.h"
#include "renderer/render_settings.h"
#include "renderer/renderer.h"
#include "renderer/scene_frame.h"
#include "renderer/shared_settings.h"
#include "rhi/backend_registry.h"
#include "rhi/backends/backends.h"
#include "rhi/device_host.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "settings_main.h"
#include "string/string.h"
#include "textures.h"
#include "build_paths.h"

using namespace vse;
using namespace particles_demo;
using particles::SimulationChoice;
using particles::SimulatorKind;
using particles_render::GpuWorldBackend;
using renderer::FrameStatus;
using renderer::RenderSettings;
using renderer::SceneFrame;
using renderer::SceneFrameSetup;
using rhi::LogRhi;
using rhi::RhiLogV;

namespace
{

constexpr int kExitOk = 0;
constexpr int kExitFailure = 1;
constexpr int kExitUsage = 2;
constexpr int kExitDeviceLost = 3;

constexpr u32 kShotWidth = 960;
constexpr u32 kShotHeight = 540;
constexpr u32 kRefWidth = kShotWidth / 8;
constexpr u32 kRefHeight = kShotHeight / 8;

struct Options
{
    const char* reference = nullptr;
    const char* write_reference = nullptr;
    const char* screenshot = nullptr;
    const char* backend = "auto";
    long tolerance = 40;  // thousandths of the mean channel difference that still matches
    long frames = 0;
    long steps = 600;
    long threads = 1;
    long reset_every = 0;
    long switch_every = 0;
    bool headless = false;
    bool hash = false;
    bool impact = false;
    bool compare = false;
    SimulationChoice simulation = SimulationChoice::Auto;
};

demo::DemoSettings* g_demo_settings = nullptr;

rhi::DeviceCreateInfo DeviceInfo()
{
    rhi::DeviceCreateInfo info;
    g_demo_settings->FillDeviceCreateInfo(&info);
    return info;
}

jobs::Scheduler::Config SchedulerFor(long threads)
{
    jobs::Scheduler::Config config;
    config.participants = static_cast<u32>(threads);
    config.pin = false;
    return config;
}

WorldOptions WorldFor(const Options& options)
{
    WorldOptions world;
    world.simulation = options.simulation;
    world.impact = options.impact;
    return world;
}

SceneFrameSetup SetupFor(rhi::Device* device, rhi::Swapchain* swapchain, const RenderSettings& settings,
                         jobs::Scheduler* scheduler)
{
    SceneFrameSetup setup;
    setup.initial_settings = &settings;
    setup.device = device;
    setup.swapchain = swapchain;
    setup.max_objects = 64;
    setup.max_lights = 8;
    setup.scheduler = scheduler;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
    return setup;
}

// The live particles of every emitter, in slot order: from the CPU's rings, or read back from the GPU's.
struct Live
{
    Vector<u32> counts;
    Vector<Vec3> positions;  // emitter after emitter, `counts` of each
    Vector<bool> child;      // a sub-emitter: its particles come from another's events
    u32 gpu_emitters = 0;
};

bool ReadLive(particles::ParticleWorld& particles, rhi::Device* device, const GpuWorldBackend* backend, Live* live)
{
    using particles_render::GpuParticleArray;
    Vector<particles::ParticleHandle> handles;
    particles.Handles(&handles);
    for (const particles::ParticleHandle handle : handles)
    {
        const usize before = live->positions.Size();
        if (particles.Simulator(handle) != SimulatorKind::Gpu)
        {
            const particles::ParticleBuffer& buffer = particles.State(handle)->buffer;
            for (u32 i = 0; i < buffer.count; ++i)
            {
                const u32 slot = buffer.Slot(i);
                if ((buffer.flags[slot] & particles::kParticleDead) == 0)
                {
                    live->positions.Push(
                        Vec3(buffer.position_x[slot], buffer.position_y[slot], buffer.position_z[slot]));
                }
            }
        }
        else
        {
            ++live->gpu_emitters;
            const particles_render::GpuParticleBuffer* ring = backend->Buffer(handle.index);
            const particles_render::SpawnRecord record = backend->Drawn(handle.index);
            Vector<u32> words;
            words.Resize(static_cast<usize>(ring->Layout().total_bytes / 4));
            if (!device->ReadbackBuffer(ring->Storage(), 0, words.Data(), words.Size() * 4))
            {
                return false;
            }
            const auto word = [&](GpuParticleArray array, u32 slot)
            { return words[static_cast<usize>(ring->Layout().offset[static_cast<u32>(array)] / sizeof(u32)) + slot]; };
            const auto value = [&](GpuParticleArray array, u32 slot)
            {
                const u32 bits = word(array, slot);
                f32 v = 0.0f;
                MemCopy(&v, &bits, sizeof(v));
                return v;
            };
            for (u32 i = 0; i < record.window_count; ++i)
            {
                const u32 slot = (record.window_first_index + i) % record.capacity;
                if ((word(GpuParticleArray::Flags, slot) & particles::kParticleDead) == 0)
                {
                    live->positions.Push(Vec3(value(GpuParticleArray::PositionX, slot),
                                              value(GpuParticleArray::PositionY, slot),
                                              value(GpuParticleArray::PositionZ, slot)));
                }
            }
        }
        live->counts.Push(static_cast<u32>(live->positions.Size() - before));
        live->child.Push(particles.Parent(handle) != particles::ParticleHandle());
    }
    return true;
}

// The farthest any particle of `a` is from the nearest particle of `b` in the same emitter; a count that differs is
// infinitely far. A sub-emitter is held to its count alone: on the GPU its parent's events come in the order the
// shader appended them, so which of its particles starts where differs from the CPU, and from run to run.
f32 Farthest(const Live& a, const Live& b)
{
    if (a.counts.Size() != b.counts.Size())
    {
        return Limits<f32>::Infinity();
    }
    f32 farthest = 0.0f;
    usize first = 0;
    for (usize e = 0; e < a.counts.Size(); ++e)
    {
        if (a.counts[e] != b.counts[e])
        {
            return Limits<f32>::Infinity();
        }
        for (usize i = first; !a.child[e] && i < first + a.counts[e]; ++i)
        {
            f32 nearest = Limits<f32>::Infinity();
            for (usize j = first; j < first + b.counts[e]; ++j)
            {
                const Vec3 d = a.positions[i] - b.positions[j];
                const f32 squared = d.x * d.x + d.y * d.y + d.z * d.z;
                nearest = squared < nearest ? squared : nearest;
            }
            farthest = nearest > farthest ? nearest : farthest;
        }
        first += a.counts[e];
    }
    return Sqrt(farthest);
}

// How far a GPU particle may be from the CPU's (metres).
constexpr f32 kCompareTolerance = 0.01f;

int RunHeadless(const Options& options, const RenderSettings& settings)
{
    jobs::Scheduler scheduler(SchedulerFor(options.threads));
    rhi::DevicePtr device;
    UniquePtr<GpuWorldBackend> backend;
    if (options.simulation != SimulationChoice::Cpu)
    {
        Array<char, 64> adapter;
        rhi::DeviceCreateInfo info;
        renderer::MakeDeviceCreateInfo(settings, DeviceInfo(), adapter.Data(), &info);
        device = rhi::CreateDevice(info);
        backend = MakeUnique<GpuWorldBackend>();
        if (device == nullptr || backend->Init(nullptr, device.Get()) != particles::Status::Ok)
        {
            if (options.simulation == SimulationChoice::Gpu)
            {
                RhiLogV(LogVerbosity::Error, "particles_demo: no device simulates particles");
                return kExitFailure;
            }
            backend.Reset();  // auto: the CPU has them all
            device.Reset();
        }
    }
    int code = kExitOk;
    {
        DemoWorld world;
        DemoWorld reference;  // --compare: the same scene on the CPU
        WorldOptions on_cpu = WorldFor(options);
        on_cpu.simulation = SimulationChoice::Cpu;
        if (!world.Build(WorldFor(options), &scheduler, backend.Get()) ||
            (options.compare && !reference.Build(on_cpu, &scheduler, nullptr)))
        {
            out::PrintError("particles_demo: %s%s\n", world.Error(), reference.Error());
            return kExitFailure;
        }
        for (long i = 0; i < options.steps; ++i)
        {
            if (device != nullptr)
            {
                device->BeginFrame();
            }
            world.Step();
            if (options.compare)
            {
                reference.Step();
            }
            if (device != nullptr)
            {
                SubmitSteps(device.Get(), backend.Get());
                device->EndFrame();
            }
        }
        if (device != nullptr)
        {
            device->WaitIdle();
        }
        Live live;
        if (!ReadLive(world.Particles(), device.Get(), backend.Get(), &live))
        {
            out::PrintError("particles_demo: the particles could not be read back\n");
            code = kExitFailure;
        }
        out::Print("particles_demo: live");
        for (const u32 count : live.counts)
        {
            out::Print(" %u", count);
        }
        out::Print("\n");
        if (options.compare && code == kExitOk && live.gpu_emitters == 0)
        {
            out::PrintError("particles_demo: no emitter ran on the GPU: there is nothing to compare\n");
            code = kExitFailure;
        }
        if (options.compare && code == kExitOk)
        {
            Live cpu;
            if (!ReadLive(reference.Particles(), nullptr, nullptr, &cpu))
            {
                code = kExitFailure;
            }
            const f32 farthest = Farthest(live, cpu);
            const bool close = farthest <= kCompareTolerance;
            out::Print(
                "particles_demo: the farthest particle outside sub-emitters is %.6f m from the CPU's (%s the %.3f m tolerance)\n",
                static_cast<f64>(farthest), close ? "within" : "OUTSIDE", static_cast<f64>(kCompareTolerance));
            code = close ? code : kExitFailure;
        }
        out::Print("particles_demo: %ld steps, %ld threads, %u emitters (%u on the GPU), %u impacts, state hash "
                   "0x%016llx\n",
                   options.steps, options.threads, world.Particles().EmitterCount(), live.gpu_emitters, world.Impacts(),
                   static_cast<unsigned long long>(world.Particles().Hash()));
    }
    backend.Reset();
    return code;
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

// Writes the reduced frame and/or compares it with the reference (a binary PPM of that size).
bool CheckReference(const Options& options, const byte* rgba)
{
    Vector<byte> reduced;
    Reduce(rgba, &reduced);
    io::Path path;
    if (options.write_reference != nullptr &&
        (!io::Path::Parse(StringView(options.write_reference), io::NativePathStyle(), &path) ||
         !demo::WritePpm(path, kRefWidth, kRefHeight, reduced.Data()).Ok()))
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: could not write %s", options.write_reference);
        return false;
    }
    if (options.reference == nullptr)
    {
        return true;
    }
    Array<char, 32> header;
    FormatTo(header.Data(), header.Size(), "P6\n%u %u\n255\n", kRefWidth, kRefHeight);
    const usize header_size = CStrLength(header.Data());
    const usize pixels = static_cast<usize>(kRefWidth) * kRefHeight * 3;
    io::FilePtr file;
    Vector<u8> bytes;
    if (!io::Path::Parse(StringView(options.reference), io::NativePathStyle(), &path) ||
        io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Failed() ||
        !io::ReadAll(*file, &bytes, 1 << 20).Ok() || bytes.Size() != header_size + pixels ||
        MemCompare(bytes.Data(), header.Data(), header_size) != 0)
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: %s is not a %ux%u binary PPM", options.reference, kRefWidth,
                kRefHeight);
        return false;
    }
    u64 total = 0;
    for (usize i = 0; i < static_cast<usize>(kRefWidth) * kRefHeight; ++i)
    {
        for (usize c = 0; c < 3; ++c)
        {
            const int a = static_cast<int>(reduced[i * 4 + c]);
            const int b = static_cast<int>(bytes[header_size + i * 3 + c]);
            total += static_cast<u64>(a > b ? a - b : b - a);
        }
    }
    const f64 mean = static_cast<f64>(total) / (static_cast<f64>(pixels) * 255.0);
    const bool match = mean * 1000.0 <= static_cast<f64>(options.tolerance);
    RhiLogV(match ? LogVerbosity::Info : LogVerbosity::Error,
            "particles_demo: the frame %s the reference (mean difference %.4f, tolerance %.4f)",
            match ? "matches" : "differs from", mean, static_cast<f64>(options.tolerance) / 1000.0);
    return match;
}

int RunScreenshot(const Options& options, const RenderSettings& settings)
{
    jobs::Scheduler scheduler(SchedulerFor(options.threads));
    Array<char, 64> adapter;
    rhi::DeviceCreateInfo info;
    renderer::MakeDeviceCreateInfo(settings, DeviceInfo(), adapter.Data(), &info);
    rhi::DevicePtr device = rhi::CreateDevice(info);
    if (device == nullptr)
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: no %s device", demo::BackendLabel(info.backend));
        return kExitFailure;
    }
    rhi::TextureDesc td;
    td.width = kShotWidth;
    td.height = kShotHeight;
    td.format = rhi::Format::RGBA8_SRGB;
    td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
    const rhi::TextureHandle target = device->CreateTexture(td);
    int code = kExitFailure;
    {
        GpuWorldBackend backend;
        const bool gpu_ok = options.simulation != SimulationChoice::Cpu &&
                            backend.Init(nullptr, device.Get()) == particles::Status::Ok;
        DemoWorld world;
        SceneFrame frame;
        DemoGpu gpu;
        if (!world.Build(WorldFor(options), &scheduler, gpu_ok ? &backend : nullptr))
        {
            out::PrintError("particles_demo: %s\n", world.Error());
        }
        else if (!target.IsValid() || !frame.Create(SetupFor(device.Get(), nullptr, settings, &scheduler)))
        {
            RhiLogV(LogVerbosity::Error, "particles_demo: could not create the target or the frame");
        }
        else if (!gpu.Create(device.Get(), nullptr, &frame, &world, gpu_ok ? &backend : nullptr))
        {
            RhiLogV(LogVerbosity::Error, "particles_demo: %s", gpu.Error());
        }
        else
        {
            renderer::FrameTarget ft;
            ft.texture = target;
            ft.width = kShotWidth;
            ft.height = kShotHeight;
            ft.format = rhi::Format::RGBA8_SRGB;
            ft.initial = rhi::ResourceState::Undefined;
            ft.final_state = rhi::ResourceState::CopySrc;
            FrameStatus status = FrameStatus::Ok;
            const long frames = options.frames > 0 ? options.frames : 240;
            for (long i = 0; i < frames && status == FrameStatus::Ok; ++i)
            {
                world.Step();
                gpu.Sync();
                renderer::Camera camera = DemoCamera(static_cast<f32>(kShotWidth) / static_cast<f32>(kShotHeight));
                frame.SetTime(static_cast<f32>(i) * kStepSeconds, kStepSeconds);
                status = frame.Render(&gpu.Scene(), &camera, &ft);
                ft.initial = rhi::ResourceState::CopySrc;
            }
            Vector<byte> pixels;
            pixels.Resize(static_cast<usize>(kShotWidth) * kShotHeight * 4);
            device->WaitIdle();
            io::Path file;
            const particles::WorldStats stats = world.Particles().Stats();
            if (status != FrameStatus::Ok)
            {
                RhiLogV(LogVerbosity::Error, "particles_demo: a frame failed: %s", frame.LastError());
                code = device->DeviceLost() ? kExitDeviceLost : kExitFailure;
            }
            else if (!device->ReadbackTexture(target, 0, 0, pixels.Data(), pixels.Size(), rhi::ResourceState::CopySrc))
            {
                RhiLogV(LogVerbosity::Error, "particles_demo: could not read the image back");
            }
            else if (!io::Path::Parse(StringView(options.screenshot), io::NativePathStyle(), &file) ||
                     !demo::WritePpm(file, kShotWidth, kShotHeight, pixels.Data()).Ok())
            {
                RhiLogV(LogVerbosity::Error, "particles_demo: could not write %s", options.screenshot);
            }
            else if (CheckReference(options, pixels.Data()))
            {
                RhiLogV(LogVerbosity::Info,
                        "particles_demo: wrote %s (%u emitters on the GPU, %u on the CPU, %u draws)",
                        options.screenshot, stats.gpu_emitters, stats.cpu_emitters, gpu.Pass().Stats().draws);
                code = kExitOk;
            }
        }
        device->WaitIdle();
        gpu.Destroy();
        frame.Destroy();
    }
    if (target.IsValid())
    {
        device->DestroyTexture(target);
    }
    device.Reset();
    return code;
}

int RunWindow(const Options& options, const RenderSettings& settings)
{
    jobs::Scheduler scheduler(SchedulerFor(options.threads));
    os::InputState input;
    os::PlatformWindowHost window_host;
    if (!window_host.Open(os::ParseWindowBackend(StringView(options.backend)), "particles_demo", 1280, 720, &input))
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: could not open a window");
        return kExitFailure;
    }
    os::Window* window = window_host.Get();
    rhi::DeviceCreateInfo base = DeviceInfo();
    base.window = window;
    Array<char, 64> adapter;
    rhi::DeviceCreateInfo info;
    renderer::MakeDeviceCreateInfo(settings, base, adapter.Data(), &info);
    renderer::DeviceResources registry;
    rhi::DeviceHost host;
    host.AddObserver(&registry, 0);
    if (!host.Create(info, renderer::MakeSwapchainDesc(settings)))
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: no %s device can present to this window (%s)",
                demo::BackendLabel(info.backend), host.LastError());
        return kExitFailure;
    }
    int code = kExitOk;
    {
        GpuWorldBackend backend;
        const bool gpu_ok = backend.Init(&registry, host.GetDevice()) == particles::Status::Ok;
        DemoWorld world;
        SceneFrame frame;
        DemoGpu gpu;
        SceneFrameSetup setup = SetupFor(host.GetDevice(), host.GetSwapchain(), settings, &scheduler);
        setup.resources = &registry;
        setup.host = &host;
        setup.create_info = base;
        setup.window = window;
        if (!world.Build(WorldFor(options), &scheduler, gpu_ok ? &backend : nullptr))
        {
            out::PrintError("particles_demo: %s\n", world.Error());
            code = kExitFailure;
        }
        else if (!frame.Create(setup))
        {
            RhiLogV(LogVerbosity::Error, "particles_demo: could not create the frame");
            code = kExitFailure;
        }
        else if (!gpu.Create(host.GetDevice(), &registry, &frame, &world, gpu_ok ? &backend : nullptr))
        {
            RhiLogV(LogVerbosity::Error, "particles_demo: %s", gpu.Error());
            code = kExitFailure;
        }
        else
        {
            renderer::Renderer& renderer = *frame.GetRenderer();
            struct ResetParts
            {
                SceneFrame* frame;
                DemoGpu* gpu;
            } parts{&frame, &gpu};
            renderer.SetResetCallbacks(
                [](void*, const char*) {},
                [](void* user, bool)
                {
                    auto* p = static_cast<ResetParts*>(user);
                    renderer::Renderer* r = p->frame->GetRenderer();
                    p->gpu->Rebind(r->GetDevice());  // also when there is no device: it must not keep the old one
                    if (r->GetDevice() != nullptr)
                    {
                        p->frame->Rebind(r->GetDevice(), r->GetSwapchain());
                    }
                },
                &parts);
            frame.SetOverlayScale(window->ContentScale());
            const f64 start = static_cast<f64>(os::MonotonicTimeNanos()) * 1e-9;
            f64 previous = start;
            f64 accumulator = 0.0;
            long frames = 0;
            long switches = 0;
            bool overlay_on = true;
            bool debug_view = false;
            bool stop = false;
            particles::WorldStats before;
            os::KeyboardState keys_before;
            const auto pressed = [&](os::Key key) { return input.keyboard.IsDown(key) && !keys_before.IsDown(key); };
            const auto switch_simulator = [&]()
            {
                world.SetSimulation(world.Simulation() == SimulationChoice::Cpu ? SimulationChoice::Auto
                                                                                : SimulationChoice::Cpu);
                ++switches;
            };
            auto draw = [&]()
            {
                if (stop || (options.frames > 0 && frames >= options.frames))
                {
                    return;
                }
                const f64 now = static_cast<f64>(os::MonotonicTimeNanos()) * 1e-9;
                const f64 dt = now - previous < 0.1 ? now - previous : 0.1;
                previous = now;
                if (pressed(os::Key::Escape))
                {
                    stop = true;
                    return;
                }
                if (pressed(os::Key::F1))
                {
                    overlay_on = !overlay_on;
                }
                if (pressed(os::Key::D))
                {
                    debug_view = !debug_view;
                    gpu.Pass().SetDebugView(debug_view);
                }
                if (pressed(os::Key::S))
                {
                    switch_simulator();
                }
                keys_before = input.keyboard;
                // Fixed steps; a frame does as many as it owes (at most 4).
                accumulator += dt;
                for (int n = 0; n < 4 && accumulator >= kStepSeconds; ++n)
                {
                    world.Step();
                    accumulator -= kStepSeconds;
                }
                if (accumulator >= kStepSeconds)
                {
                    accumulator = 0.0;  // too slow to keep up: drop the backlog rather than race through it later
                }
                gpu.Sync();
                particles::ParticleRenderNumbers numbers;
                numbers.gpu_steps = backend.PendingSteps();
                const particles_render::ParticleFrameStats& drawn = gpu.Pass().Stats();
                numbers.draws = drawn.draws;
                numbers.sorted_draws = drawn.sorted_draws;
                numbers.sorted_particles = drawn.sorted_instances;
                numbers.bytes_uploaded = drawn.bytes_uploaded;
                Array<char, 512> text;
                particles::StatsText(particles::GatherStats(world.Particles(), before, numbers), text.Data(),
                                     text.Size());
                before = world.Particles().Stats();
                frame.SetOverlay(overlay_on, StringView("particles: S simulator, D overdraw, F1 overlay"),
                                 StringView(text.Data()));
                rhi::Swapchain* swapchain = renderer.GetSwapchain();
                renderer::Camera camera = DemoCamera(swapchain != nullptr && swapchain->Height() > 0
                                                         ? static_cast<f32>(swapchain->Width()) /
                                                               static_cast<f32>(swapchain->Height())
                                                         : 16.0f / 9.0f);
                frame.SetTime(static_cast<f32>(now - start), static_cast<f32>(dt));
                const FrameStatus status = frame.Render(&gpu.Scene(), &camera, nullptr);
                if (status == FrameStatus::DeviceLost && renderer.IsBroken())
                {
                    RhiLogV(LogVerbosity::Error, "particles_demo: the GPU device was lost; stopping");
                    code = kExitDeviceLost;
                    stop = true;
                    return;
                }
                if (status == FrameStatus::Failed)
                {
                    RhiLogV(LogVerbosity::Error, "particles_demo: a frame failed: %s", frame.LastError());
                    code = kExitFailure;
                    stop = true;
                    return;
                }
                if (status == FrameStatus::Skipped)
                {
                    os::SleepNanos(10 * 1000 * 1000);
                }
                ++frames;
                if (options.switch_every > 0 && frames % options.switch_every == 0)
                {
                    switch_simulator();
                }
                if (options.reset_every > 0 && frames % options.reset_every == 0)
                {
                    renderer.ForceDeviceReset();
                }
            };
            using Draw = decltype(draw);
            window->SetModalLoopCallback([](void* user) { (*static_cast<Draw*>(user))(); }, &draw);
            while (!stop && !window->ShouldClose() && (options.frames <= 0 || frames < options.frames))
            {
                input.BeginFrame();
                window->PumpEvents();
                if (!stop)
                {
                    draw();
                }
            }
            window->SetModalLoopCallback(nullptr, nullptr);
            if (code == kExitOk)
            {
                const particles::WorldStats stats = world.Particles().Stats();
                RhiLogV(LogVerbosity::Info,
                        "particles_demo: showed the scene for %ld frames (%u emitters on the GPU, %u on the CPU, %ld "
                        "switches)",
                        frames, stats.gpu_emitters, stats.cpu_emitters, switches);
            }
            if (host.GetDevice() != nullptr)
            {
                host.GetDevice()->WaitIdle();
            }
        }
        gpu.Destroy();
        frame.Destroy();
    }
    host.Destroy();
    return code;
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

const char kUsageFormat[] =
    "usage: %s [--frames N] [--screenshot out.ppm] [--backend wayland|x11|win32|cocoa] [--simulation auto|gpu|cpu]\n"
    "          [--impact] [--threads N] [--reset-every N] [--switch-every N]\n"
    "       %s --headless [--steps N] [--threads N] [--simulation cpu|gpu] [--impact] [--hash] [--compare]\n"
    "  --frames N        stop after N frames (--screenshot: 240)\n"
    "  --screenshot P    draw offscreen, no window, and write the last frame to P (a binary PPM)\n"
    "  --reference P     compare the frame, reduced 8 times, with the image P (--tolerance N thousandths, default 40)\n"
    "  --write-reference P  write that reduced image to P\n"
    "  --simulation S    where the particles are simulated (default auto: the GPU where it can)\n"
    "  --impact          the bouncing ball and the sparks where it hits\n"
    "  --threads N       threads of the job scheduler (default 1)\n"
    "  --reset-every N   reset the graphics device every N frames\n"
    "  --switch-every N  switch between the simulators every N frames\n"
    "  --headless        no window: run the steps (--steps N, default 600), print the live counts and the state hash\n"
    "                    (a GPU emitter's particles are not in the hash)\n"
    "  --compare         (--headless) also run the scene on the CPU and report how far any particle is from it\n"
    "  --hash            accepted with --headless, which always prints the hash\n"
    "  --backend B       display backend (default: automatic)\n"
    "Keys: S switches the simulator, D shows the overdraw view, F1 hides the overlay, Escape quits.\n";

int Usage(const char* program, int code)
{
    if (code == kExitOk)
    {
        out::Print(kUsageFormat, program, program);
    }
    else
    {
        out::PrintError(kUsageFormat, program, program);
    }
    return code;
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    ::vse::rhi::RegisterCompiledBackends();
    const debug::ProgramDebugSetup debug_setup = debug::StartProgramDebugging(argc, argv);
    debug::RunCrashTest(debug_setup.crash_test);
    LogRhi.SetVerbosity(LogVerbosity::Info);
    demo::DemoSettings demo_settings;
    Array<char, 3072> usage_text;
    const os::CommandLine<HeapAllocator> native(HeapAllocator::Default(), argc, argv);
    FormatTo(usage_text.Data(), usage_text.Size(), kUsageFormat, native.ProgramName().Data(),
             native.ProgramName().Data());
    if (!demo_settings.Begin("particles_demo", usage_text.Data(), argc, argv))
    {
        return kExitUsage;
    }
    g_demo_settings = &demo_settings;
    static const Array<os::CommandLineOption, 19> kCliOptions = {os::CommandLineOption{"reference", true},
                                                                 os::CommandLineOption{"write-reference", true},
                                                                 os::CommandLineOption{"tolerance", true},
                                                                 os::CommandLineOption{"frames", true},
                                                                 os::CommandLineOption{"screenshot", true},
                                                                 os::CommandLineOption{"simulation", true},
                                                                 os::CommandLineOption{"impact", false},
                                                                 os::CommandLineOption{"threads", true},
                                                                 os::CommandLineOption{"steps", true},
                                                                 os::CommandLineOption{"reset-every", true},
                                                                 os::CommandLineOption{"switch-every", true},
                                                                 os::CommandLineOption{"headless", false},
                                                                 os::CommandLineOption{"hash", false},
                                                                 os::CommandLineOption{"compare", false},
                                                                 os::CommandLineOption{"backend", true},
                                                                 os::CommandLineOption{"help", false},
                                                                 os::CommandLineOption{"-h", false},
                                                                 debug::kCrashHandlerOption,
                                                                 debug::kCrashTestOption};
    const os::CommandLine<HeapAllocator> line(
        HeapAllocator::Default(), demo_settings.RestCount(), demo_settings.RestArgs(),
        Span<const os::CommandLineOption>(kCliOptions.Data(), kCliOptions.Size()));
    const char* program = line.ProgramName().Data();
    if (line.HasFlag("help") || line.HasFlag("-h"))
    {
        return Usage(program, kExitOk);
    }
    if (!line.Ok() || line.ArgCount() != 0)
    {
        out::PrintError("%s: %s\n", program, !line.Ok() ? line.Error().Data() : "no arguments are taken");
        return Usage(program, kExitUsage);
    }
    Options options;
    StringView value;
    if ((line.TryGetOption("frames", value) && !ParseCount(value, 0, 10000000, &options.frames)) ||
        (line.TryGetOption("steps", value) && !ParseCount(value, 1, 1000000, &options.steps)) ||
        (line.TryGetOption("threads", value) && !ParseCount(value, 1, 64, &options.threads)) ||
        (line.TryGetOption("tolerance", value) && !ParseCount(value, 0, 1000, &options.tolerance)) ||
        (line.TryGetOption("reset-every", value) && !ParseCount(value, 1, 10000000, &options.reset_every)) ||
        (line.TryGetOption("switch-every", value) && !ParseCount(value, 1, 10000000, &options.switch_every)))
    {
        out::PrintError("%s: a number is out of range\n", program);
        return Usage(program, kExitUsage);
    }
    if (line.TryGetOption("simulation", value))
    {
        if (value == StringView("auto"))
        {
            options.simulation = SimulationChoice::Auto;
        }
        else if (value == StringView("gpu"))
        {
            options.simulation = SimulationChoice::Gpu;
        }
        else if (value == StringView("cpu"))
        {
            options.simulation = SimulationChoice::Cpu;
        }
        else
        {
            out::PrintError("%s: --simulation is auto, gpu or cpu\n", program);
            return Usage(program, kExitUsage);
        }
    }
    options.headless = line.HasFlag("headless");
    options.hash = line.HasFlag("hash");
    options.compare = line.HasFlag("compare");
    options.impact = line.HasFlag("impact");
    if (line.TryGetOption("screenshot", value))
    {
        options.screenshot = value.Data();
    }
    if (line.TryGetOption("reference", value))
    {
        options.reference = value.Data();
    }
    if (line.TryGetOption("write-reference", value))
    {
        options.write_reference = value.Data();
    }
    if (line.TryGetOption("backend", value))
    {
        options.backend = value.Data();
    }
    if ((options.reset_every > 0 || options.switch_every > 0) && (options.headless || options.screenshot != nullptr))
    {
        out::PrintError("%s: --reset-every and --switch-every need a window\n", program);
        return Usage(program, kExitUsage);
    }
    {
        const int code = demo_settings.Finish();
        if (code >= 0)
        {
            return code;
        }
    }
    static demo::DemoSettings::Effective effective;
    effective = demo_settings.ReadEffective();
    options.backend = effective.window_backend;
    const RenderSettings settings = renderer::RenderSettingsFromSnapshot(demo_settings.GetRegistry(),
                                                                         *demo_settings.Get().Snapshot());
    if (options.headless)
    {
        return RunHeadless(options, settings);
    }
    if (options.screenshot != nullptr)
    {
        return RunScreenshot(options, settings);
    }
    return RunWindow(options, settings);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
