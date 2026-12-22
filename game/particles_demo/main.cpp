// particles_demo: a night scene that uses the particle system's features: a campfire (emissive flames, lit smoke,
// stretched embers that leave ash), sparks where a ball hits the floor (--impact), rain with splashes on the ground and
// on a mound (a physics height field), and a glowing orb with a ribbon. Both simulators run it.
//
//   particles_demo [--frames N] [--backend B] [--simulation auto|gpu|cpu] [--impact]      a window
//   particles_demo --screenshot out.ppm [--frames N] ...                                  draws offscreen
//   particles_demo --headless [--steps N] [--threads N] [--simulation cpu|gpu] [--impact]  no window, prints counts
//
// Keys: S switches the simulator, D shows the overdraw view, F1 hides the overlay, Escape quits.

#include "app/application.h"
#include "containers/array.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "cstr/number.h"
#include "demo_gpu.h"
#include "demo_world.h"
#include "io/file.h"
#include "io/path.h"
#include "lang/limits.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "particles/particle_debug.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "renderer/render_settings.h"
#include "renderer/shared_settings.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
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
using rhi::LogRhi;
using rhi::RhiLogV;

namespace
{

constexpr u32 kShotWidth = 960;
constexpr u32 kShotHeight = 540;
constexpr u32 kRefWidth = kShotWidth / 8;
constexpr u32 kRefHeight = kShotHeight / 8;

struct Options
{
    String<HeapAllocator> reference{HeapAllocator::Default()};  // empty: none
    String<HeapAllocator> write_reference{HeapAllocator::Default()};
    long tolerance = 40;  // thousandths of the mean channel difference that still matches
    long steps = 600;
    long threads = 1;
    long reset_every = 0;
    long switch_every = 0;
    bool impact = false;
    bool compare = false;
    SimulationChoice simulation = SimulationChoice::Auto;
};

WorldOptions WorldFor(const Options& options)
{
    WorldOptions world;
    world.simulation = options.simulation;
    world.impact = options.impact;
    return world;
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
    if (options.write_reference.Length() != 0 &&
        (!io::Path::Parse(options.write_reference.View(), io::NativePathStyle(), &path) ||
         !demo::WritePpm(path, kRefWidth, kRefHeight, reduced.Data()).Ok()))
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: could not write %s", options.write_reference.CStr());
        return false;
    }
    if (options.reference.Length() == 0)
    {
        return true;
    }
    Array<char, 32> header;
    FormatTo(header.Data(), header.Size(), "P6\n%u %u\n255\n", kRefWidth, kRefHeight);
    const usize header_size = CStrLength(header.Data());
    const usize pixels = static_cast<usize>(kRefWidth) * kRefHeight * 3;
    io::FilePtr file;
    Vector<u8> bytes;
    if (!io::Path::Parse(options.reference.View(), io::NativePathStyle(), &path) ||
        io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Failed() ||
        !io::ReadAll(*file, &bytes, 1 << 20).Ok() || bytes.Size() != header_size + pixels ||
        MemCompare(bytes.Data(), header.Data(), header_size) != 0)
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: %s is not a %ux%u binary PPM", options.reference.CStr(),
                kRefWidth, kRefHeight);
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
    "usage: particles_demo [--screenshot out.ppm] [--backend wayland|x11|win32|cocoa] [--simulation auto|gpu|cpu]\n"
    "          [--impact] [--threads N] [--reset-every N] [--switch-every N]\n"
    "       particles_demo --headless [--steps N] [--threads N] [--simulation cpu|gpu] [--impact] [--hash] [--compare]\n"
    "  --screenshot P    draw offscreen, no window, and write the frame after 240 steps (--frames N) to P (a binary PPM)\n"
    "  --reference P     compare the frame, reduced 8 times, with the image P (--tolerance N thousandths, default 40)\n"
    "  --write-reference P  write that reduced image to P\n"
    "  --simulation S    where the particles are simulated (default auto: the GPU where it can)\n"
    "  --impact          the bouncing ball and the sparks where it hits\n"
    "  --threads N       threads of the job scheduler (default 1)\n"
    "  --reset-every N   reset the graphics device every N frames\n"
    "  --switch-every N  switch between the simulators every N frames\n"
    "  --steps N         (--headless) the steps to run, default 600; prints the live counts and the state hash\n"
    "                    (a GPU emitter's particles are not in the hash)\n"
    "  --compare         (--headless) also run the scene on the CPU and report how far any particle is from it\n"
    "  --hash            accepted with --headless, which always prints the hash\n"
    "Keys: S switches the simulator, D shows the overdraw view, F1 hides the overlay, Escape quits.\n";

const os::CommandLineOption kOptions[] = {
    {"reference", true},    {"write-reference", true}, {"tolerance", true}, {"simulation", true},
    {"impact", false},      {"threads", true},         {"steps", true},     {"reset-every", true},
    {"switch-every", true}, {"hash", false},           {"compare", false},
};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "particles_demo";
    desc.usage = kUsage;
    desc.options = Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0]));
    desc.fixed_tick_rate = true;  // the particle worlds and the shader time step 1/60 s
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = kShotWidth;
    desc.screenshot_height = kShotHeight;
    desc.screenshot_frames = 240;
    return desc;
}

class ParticlesDemo final : public app::Application
{
public:
    ParticlesDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    jobs::Scheduler::Config OnSchedulerConfig() override;
    void OnSceneSetup(renderer::SceneFrameSetup& setup) override;
    bool OnStart() override;
    void OnDeviceReset(rhi::Device* device) override { gpu_.Rebind(device); }
    void OnInput(const app::Input& input) override;
    void OnTick(const loop::TickInfo& tick, const app::Input& input) override;
    void OnFrame(f64 seconds) override;
    void OnRender(f32 alpha) override;
    bool OnScreenshot(Span<const byte> rgba, u32 width, u32 height) override;
    void OnShutdown() override;

private:
    bool StartHeadless();
    void ReportHeadless();
    void SwitchSimulator();
    // Headless: there is no window or picture, only the steps.
    bool StepsOnly() const { return Headless() && !Screenshot(); }

    Options options_;
    // In this order: the backend outlives the worlds that use it, and its device outlives it.
    rhi::DevicePtr device_;  // headless only: the device the GPU simulation runs on
    UniquePtr<GpuWorldBackend> backend_;
    DemoWorld world_;
    DemoWorld reference_;  // --compare: the same scene on the CPU
    DemoGpu gpu_;
    particles::WorldStats before_;
    long frames_ = 0;
    long switches_ = 0;
    bool overlay_on_ = true;
    bool debug_view_ = false;
    bool started_ = false;
};

bool ParticlesDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("particles_demo: no arguments are taken\n");
        return false;
    }
    StringView value;
    if ((line.TryGetOption("steps", value) && !ParseCount(value, 1, 1000000, &options_.steps)) ||
        (line.TryGetOption("threads", value) && !ParseCount(value, 1, 64, &options_.threads)) ||
        (line.TryGetOption("tolerance", value) && !ParseCount(value, 0, 1000, &options_.tolerance)) ||
        (line.TryGetOption("reset-every", value) && !ParseCount(value, 1, 10000000, &options_.reset_every)) ||
        (line.TryGetOption("switch-every", value) && !ParseCount(value, 1, 10000000, &options_.switch_every)))
    {
        out::PrintError("particles_demo: a number is out of range\n");
        return false;
    }
    if (line.TryGetOption("simulation", value))
    {
        if (value == StringView("auto"))
        {
            options_.simulation = SimulationChoice::Auto;
        }
        else if (value == StringView("gpu"))
        {
            options_.simulation = SimulationChoice::Gpu;
        }
        else if (value == StringView("cpu"))
        {
            options_.simulation = SimulationChoice::Cpu;
        }
        else
        {
            out::PrintError("particles_demo: --simulation is auto, gpu or cpu\n");
            return false;
        }
    }
    options_.compare = line.HasFlag("compare");
    options_.impact = line.HasFlag("impact");
    if (line.TryGetOption("reference", value))
    {
        options_.reference = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if (line.TryGetOption("write-reference", value))
    {
        options_.write_reference = String<HeapAllocator>(HeapAllocator::Default(), value);
    }
    if ((options_.reset_every > 0 || options_.switch_every > 0) && Headless())
    {
        out::PrintError("particles_demo: --reset-every and --switch-every need a window\n");
        return false;
    }
    if (StepsOnly())
    {
        SetFrames(static_cast<u64>(options_.steps));
    }
    return true;
}

jobs::Scheduler::Config ParticlesDemo::OnSchedulerConfig()
{
    jobs::Scheduler::Config config;
    config.participants = static_cast<u32>(options_.threads);
    config.pin = false;
    return config;
}

void ParticlesDemo::OnSceneSetup(renderer::SceneFrameSetup& setup)
{
    setup.max_objects = 64;
    setup.max_lights = 8;
    setup.font_path = vse::build_paths::LIBERATION_SANS_FONT_FILE;
}

// The device the GPU simulation runs on without a window. With `auto`, a machine that has none simulates on the CPU.
bool ParticlesDemo::StartHeadless()
{
    if (options_.simulation != SimulationChoice::Cpu)
    {
        const RenderSettings settings = renderer::RenderSettingsFromSnapshot(Settings().GetRegistry(),
                                                                             *Settings().Get().Snapshot());
        rhi::DeviceCreateInfo base;
        Settings().FillDeviceCreateInfo(&base);
        Array<char, 64> adapter;
        rhi::DeviceCreateInfo info;
        renderer::MakeDeviceCreateInfo(settings, base, adapter.Data(), &info);
        device_ = rhi::CreateDevice(info);
        backend_ = MakeUnique<GpuWorldBackend>();
        if (device_ == nullptr || backend_->Init(nullptr, device_.Get()) != particles::Status::Ok)
        {
            if (options_.simulation == SimulationChoice::Gpu)
            {
                RhiLogV(LogVerbosity::Error, "particles_demo: no device simulates particles");
                return false;
            }
            backend_.Reset();  // auto: the CPU has them all
            device_.Reset();
        }
    }
    WorldOptions on_cpu = WorldFor(options_);
    on_cpu.simulation = SimulationChoice::Cpu;
    if (!world_.Build(WorldFor(options_), &Jobs(), backend_.Get()) ||
        (options_.compare && !reference_.Build(on_cpu, &Jobs(), nullptr)))
    {
        out::PrintError("particles_demo: %s%s\n", world_.Error(), reference_.Error());
        return false;
    }
    return true;
}

bool ParticlesDemo::OnStart()
{
    if (StepsOnly())
    {
        started_ = StartHeadless();
        return started_;
    }
    backend_ = MakeUnique<GpuWorldBackend>();
    // A window can switch simulators, so it has the GPU's from the start whatever it starts on; a screenshot cannot.
    if ((Window() == nullptr && options_.simulation == SimulationChoice::Cpu) ||
        backend_->Init(&Gpu().Resources(), Gpu().Device()) != particles::Status::Ok)
    {
        backend_.Reset();
    }
    if (!world_.Build(WorldFor(options_), &Jobs(), backend_.Get()))
    {
        out::PrintError("particles_demo: %s\n", world_.Error());
        return false;
    }
    if (!gpu_.Create(Gpu().Device(), &Gpu().Resources(), Gpu().Scene(), &world_, backend_.Get()))
    {
        RhiLogV(LogVerbosity::Error, "particles_demo: %s", gpu_.Error());
        return false;
    }
    if (Window() != nullptr)
    {
        Gpu().Scene()->SetOverlayScale(Window()->ContentScale());
    }
    started_ = true;
    return true;
}

void ParticlesDemo::SwitchSimulator()
{
    world_.SetSimulation(world_.Simulation() == SimulationChoice::Cpu ? SimulationChoice::Auto : SimulationChoice::Cpu);
    ++switches_;
}

void ParticlesDemo::OnInput(const app::Input& input)
{
    if (input.edges.Pressed(os::Key::Escape))
    {
        Quit(0);
    }
    if (input.edges.Pressed(os::Key::F1))
    {
        overlay_on_ = !overlay_on_;
    }
    if (input.edges.Pressed(os::Key::D))
    {
        debug_view_ = !debug_view_;
        gpu_.Pass().SetDebugView(debug_view_);
    }
    if (input.edges.Pressed(os::Key::S))
    {
        SwitchSimulator();
    }
}

void ParticlesDemo::OnTick(const loop::TickInfo&, const app::Input&)
{
    const bool submit = StepsOnly() && device_ != nullptr;  // with a picture, the frame's passes submit the steps
    if (submit)
    {
        device_->BeginFrame();
    }
    world_.Step();
    if (options_.compare && StepsOnly())
    {
        reference_.Step();
    }
    if (submit)
    {
        SubmitSteps(device_.Get(), backend_.Get());
        device_->EndFrame();
    }
}

void ParticlesDemo::OnFrame(f64)
{
    if (Window() == nullptr)
    {
        return;
    }
    ++frames_;
    if (options_.switch_every > 0 && frames_ % options_.switch_every == 0)
    {
        SwitchSimulator();
    }
    if (options_.reset_every > 0 && frames_ % options_.reset_every == 0)
    {
        Gpu().Scene()->GetRenderer()->ForceDeviceReset();
    }
}

void ParticlesDemo::OnRender(f32)
{
    gpu_.Sync();
    if (Window() != nullptr)
    {
        particles::ParticleRenderNumbers numbers;
        numbers.gpu_steps = backend_ != nullptr ? backend_->PendingSteps() : 0;
        const particles_render::ParticleFrameStats& drawn = gpu_.Pass().Stats();
        numbers.draws = drawn.draws;
        numbers.sorted_draws = drawn.sorted_draws;
        numbers.sorted_particles = drawn.sorted_instances;
        numbers.bytes_uploaded = drawn.bytes_uploaded;
        Array<char, 512> text;
        particles::StatsText(particles::GatherStats(world_.Particles(), before_, numbers), text.Data(), text.Size());
        before_ = world_.Particles().Stats();
        Gpu().Scene()->SetOverlay(overlay_on_, StringView("particles: S simulator, D overdraw, F1 overlay"),
                                  StringView(text.Data()));
    }
    Draw(gpu_.Scene(), DemoCamera(Gpu().AspectRatio()));
}

bool ParticlesDemo::OnScreenshot(Span<const byte> rgba, u32, u32)
{
    if (!CheckReference(options_, rgba.Data()))
    {
        return false;
    }
    const particles::WorldStats stats = world_.Particles().Stats();
    RhiLogV(LogVerbosity::Info, "particles_demo: wrote %s (%u emitters on the GPU, %u on the CPU, %u draws)",
            ScreenshotPath(), stats.gpu_emitters, stats.cpu_emitters, gpu_.Pass().Stats().draws);
    return true;
}

void ParticlesDemo::ReportHeadless()
{
    if (device_ != nullptr)
    {
        device_->WaitIdle();
    }
    Live live;
    if (!ReadLive(world_.Particles(), device_.Get(), backend_.Get(), &live))
    {
        out::PrintError("particles_demo: the particles could not be read back\n");
        Fail();
        return;
    }
    out::Print("particles_demo: live");
    for (const u32 count : live.counts)
    {
        out::Print(" %u", count);
    }
    out::Print("\n");
    if (options_.compare && live.gpu_emitters == 0)
    {
        out::PrintError("particles_demo: no emitter ran on the GPU: there is nothing to compare\n");
        Fail();
    }
    else if (options_.compare)
    {
        Live cpu;
        if (!ReadLive(reference_.Particles(), nullptr, nullptr, &cpu))
        {
            Fail();
        }
        const f32 farthest = Farthest(live, cpu);
        const bool close = farthest <= kCompareTolerance;
        out::Print(
            "particles_demo: the farthest particle outside sub-emitters is %.6f m from the CPU's (%s the %.3f m tolerance)\n",
            static_cast<f64>(farthest), close ? "within" : "OUTSIDE", static_cast<f64>(kCompareTolerance));
        if (!close)
        {
            Fail();
        }
    }
    out::Print(
        "particles_demo: %ld steps, %ld threads, %u emitters (%u on the GPU), %u impacts, state hash 0x%016llx\n",
        options_.steps, options_.threads, world_.Particles().EmitterCount(), live.gpu_emitters, world_.Impacts(),
        static_cast<unsigned long long>(world_.Particles().Hash()));
}

void ParticlesDemo::OnShutdown()
{
    if (!started_ || ExitCode() != 0)
    {
        return;
    }
    if (StepsOnly())
    {
        ReportHeadless();
    }
    else if (Window() != nullptr)
    {
        const particles::WorldStats stats = world_.Particles().Stats();
        RhiLogV(LogVerbosity::Info,
                "particles_demo: showed the scene for %ld frames (%u emitters on the GPU, %u on the CPU, %ld switches)",
                frames_, stats.gpu_emitters, stats.cpu_emitters, switches_);
    }
}

}  // namespace

int EngineMain(int argc, char** argv)
{
    LogRhi.SetVerbosity(LogVerbosity::Info);
    ParticlesDemo demo;
    return demo.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
