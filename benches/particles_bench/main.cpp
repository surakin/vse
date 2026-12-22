// particles_bench: what particles cost. Run by hand in a Release build; the numbers are recorded in
// docs/guide/particles.md ("Cost"). `--quick` uses tiny sizes, for the test that keeps the program working.
//
//   particles_bench [--scene sim|sort|fill|switch|memory|all] [--quick]
//
// The GPU scenes need a device with compute shaders; without one they say so and are left out. GPU times are wall
// times of submitting the work and waiting for the device, so they include the submission.

#include "containers/array.h"
#include "containers/vector.h"
#include "debug/program_setup.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "os/command_line.h"
#include "os/os.h"
#include "particles/particle_sort.h"
#include "particles/particle_world.h"
#include "particles_render/gpu_particle_sort.h"
#include "particles_render/gpu_world_backend.h"
#include "particles_render/particle_pass.h"
#include "renderer/camera.h"
#include "renderer/device_resources.h"
#include "renderer/render_scene.h"
#include "renderer/render_settings.h"
#include "renderer/scene_frame.h"
#include "renderer/shared_settings.h"
#include "rhi/backend_registry.h"
#include "rhi/backends/backends.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "settings_main.h"
#include "string/string.h"

using namespace vse;
using particles_render::GpuParticleSort;
using particles_render::GpuWorldBackend;

namespace
{

constexpr u64 kFrame = 16666667;
constexpr u32 kEmitters = 16;  // one job each: what the threads share

f64 NowMs()
{
    return static_cast<f64>(os::MonotonicTimeNanos()) * 1e-6;
}

particles::ParticleConfig PbConfig(particles::SimulationChoice simulation)
{
    particles::ParticleConfig config;
    config.simulation = simulation;
    config.max_particles = 4u << 20;
    config.max_particles_cpu = 4u << 20;
    config.max_per_emitter = particles::kMaxEmitterParticles;
    return config;
}

// Ballistic particles: born with a speed, pulled down, nothing else.
particles::EmitterDesc Ballistic(u32 capacity, f32 lifetime, f32 rate)
{
    particles::EmitterDesc d;
    d.capacity = capacity;
    d.lifetime = {lifetime, lifetime};
    d.spawn.rate = rate;
    d.speed = {1.0f, 5.0f};
    d.spread = 1.0f;
    d.force_count = 1;
    d.forces[0].kind = particles::ForceKind::Gravity;
    d.forces[0].vector = Vec3(0.0f, -9.81f, 0.0f);
    return d;
}

// `total` particles in `emitters` emitters, all born at once and never dying while measured.
struct Burst
{
    particles::ParticleWorld world;
    Vector<particles::ParticleHandle> handles;

    Burst(u32 total, u32 emitters, particles::SimulationChoice simulation, jobs::Scheduler* scheduler,
          particles::ParticleGpuBackend* backend)
        : world(PbConfig(simulation), scheduler)
    {
        if (backend != nullptr)
        {
            world.SetGpuBackend(backend);
        }
        for (u32 i = 0; i < emitters; ++i)
        {
            particles::EmitterDesc d = Ballistic(total / emitters, 600.0f, 0.0f);
            d.seed = i + 1;
            d.spawn.burst_count = 1;
            d.spawn.bursts[0].count = total / emitters;
            particles::ParticleHandle h;
            if (world.Create(d, particles::EmitterOptions(), &h) == particles::Status::Ok)
            {
                handles.Push(h);
            }
        }
        world.Update(kFrame);
    }
    // Every emitter was made and holds particles, on the simulator it was asked of.
    bool Ran(u32 emitters, particles::SimulatorKind simulator) const
    {
        bool ran = handles.Size() == emitters;
        for (const particles::ParticleHandle h : handles)
        {
            ran = ran && world.Simulator(h) == simulator && world.Count(h) > 0;
        }
        return ran;
    }
    u64 Held() const
    {
        u64 held = 0;
        for (const particles::ParticleHandle h : handles)
        {
            held += world.Count(h);
        }
        return held;
    }
};

struct Gpu
{
    rhi::DevicePtr device;
    UniquePtr<GpuWorldBackend> backend;
    u32 failures = 0;  // of any scene: the program then fails

    void Check(bool ok, const char* what)
    {
        if (!ok)
        {
            ++failures;
            out::PrintError("particles_bench: FAILED: %s\n", what);
        }
    }

    // Records `record` into a list, submits it and waits; returns the milliseconds, negative when it failed.
    template <class Fn> f64 Run(Fn record)
    {
        const f64 t0 = NowMs();
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        bool ok = list != nullptr;
        if (ok)
        {
            list->Begin();
            record(list);
            list->End();
            rhi::CommandList* lists[] = {list};
            ok = device->Submit(lists, 1) != 0;
        }
        device->EndFrame();
        device->WaitIdle();
        Check(ok, "a list could not be submitted");
        return NowMs() - t0;
    }
    // A new backend: a world's slots are its own.
    bool NewBackend()
    {
        backend = MakeUnique<GpuWorldBackend>();
        return backend->Init(nullptr, device.Get()) == particles::Status::Ok;
    }
};

void SceneSim(Gpu* gpu, bool quick)
{
    const u32 sizes[3] = {10000, 100000, 1000000};
    const u32 frames = quick ? 4 : 60;
    for (const u32 size : sizes)
    {
        const u32 total = quick ? size / 1000 * kEmitters : size / kEmitters * kEmitters;
        const u32 thread_counts[3] = {1, 4, 16};
        for (const u32 threads : thread_counts)
        {
            jobs::Scheduler::Config sc;
            sc.participants = threads;
            sc.pin = false;
            jobs::Scheduler scheduler(sc);
            Burst burst(total, kEmitters, particles::SimulationChoice::Cpu, &scheduler, nullptr);
            burst.world.Update(kFrame);
            const f64 t0 = NowMs();
            for (u32 i = 0; i < frames; ++i)
            {
                burst.world.Update(kFrame);
            }
            const f64 ms = (NowMs() - t0) / frames;
            gpu->Check(burst.Ran(kEmitters, particles::SimulatorKind::Cpu), "sim: the cpu emitters");
            out::Print("sim: cpu %2u threads %8llu particles %9.3f ms a step %9.0f particles/ms\n", threads,
                       static_cast<unsigned long long>(burst.Held()), ms, static_cast<f64>(burst.Held()) / ms);
        }
        if (gpu->device == nullptr)
        {
            continue;
        }
        if (!gpu->NewBackend())
        {
            gpu->Check(false, "sim: no gpu backend");
            continue;
        }
        Burst burst(total, kEmitters, particles::SimulationChoice::Auto, nullptr, gpu->backend.Get());
        gpu->Run([&](rhi::CommandList* list) { gpu->backend->Record(list); });  // the spawn
        for (u32 i = 0; i < frames; ++i)
        {
            burst.world.Update(kFrame);
        }
        const f64 ms = gpu->Run([&](rhi::CommandList* list) { gpu->backend->Record(list); }) / frames;
        gpu->Check(burst.Ran(kEmitters, particles::SimulatorKind::Gpu), "sim: the gpu emitters");
        out::Print("sim: gpu            %8llu particles %9.3f ms a step %9.0f particles/ms\n",
                   static_cast<unsigned long long>(burst.Held()), ms, static_cast<f64>(burst.Held()) / ms);
    }
}

void SceneSort(Gpu* gpu, bool quick)
{
    const u32 sizes[3] = {10000, 100000, 1000000};
    const u32 repeats = quick ? 1 : 10;
    particles::SortView view;
    view.eye = Vec3(0.0f, 2.0f, 30.0f);
    for (const u32 size : sizes)
    {
        const u32 total = quick ? size / 1000 : size;
        {
            Burst burst(total, 1, particles::SimulationChoice::Cpu, nullptr, nullptr);
            for (u32 i = 0; i < 30; ++i)
            {
                burst.world.Update(kFrame);
            }
            particles::SortScratch scratch;
            Vector<u32> order;
            const particles::ParticleBuffer& buffer = burst.world.State(burst.handles[0])->buffer;
            bool ok = true;
            const f64 t0 = NowMs();
            for (u32 i = 0; i < repeats; ++i)
            {
                ok = particles::SortParticles(buffer, particles::SortMode::Distance, view, &scratch, &order) ==
                         particles::Status::Ok &&
                     ok;
            }
            const f64 ms = (NowMs() - t0) / repeats;
            gpu->Check(ok && order.Size() == total, "sort: the cpu sort");
            out::Print("sort: cpu %8u particles %9.3f ms\n", total, ms);
        }
        if (gpu->device == nullptr)
        {
            continue;
        }
        if (!gpu->NewBackend())
        {
            gpu->Check(false, "sort: no gpu backend");
            continue;
        }
        Burst burst(total, 1, particles::SimulationChoice::Auto, nullptr, gpu->backend.Get());
        for (u32 i = 0; i < 30; ++i)
        {
            burst.world.Update(kFrame);
        }
        gpu->Run([&](rhi::CommandList* list) { gpu->backend->Record(list); });
        GpuParticleSort sort;
        if (!burst.Ran(1, particles::SimulatorKind::Gpu) ||
            sort.Init(nullptr, gpu->device.Get(), gpu->backend->Buffer(0)) != particles::Status::Ok)
        {
            gpu->Check(false, "sort: no gpu sorter");
            continue;
        }
        bool sorted = true;
        const f64 ms = gpu->Run(
                           [&](rhi::CommandList* list)
                           {
                               for (u32 i = 0; i < repeats; ++i)
                               {
                                   rhi::ResourceState* ring = gpu->backend->RingState(0);
                                   sorted = sort.Record(list, gpu->backend->Drawn(0), view, *ring) && sorted;
                                   *ring = rhi::ResourceState::ShaderRead;
                               }
                           }) /
                       repeats;
        gpu->Check(sorted, "sort: the gpu sort");
        out::Print("sort: gpu %8u particles %9.3f ms\n", total, ms);
    }
}

// The pass alone: `layers` particles that each cover the whole picture.
struct Fill
{
    particles_render::ParticlePass pass;
    particles_render::ParticleDraw draw;
    u32 layers = 0;

    static void Compose(const renderer::FrameContext& context, void* user, const renderer::GBufferTargets& targets,
                        renderer::GraphResource accum)
    {
        Fill* self = static_cast<Fill*>(user);
        if (self->layers == 0)
        {
            return;
        }
        particles_render::ParticleView view = particles_render::MakeParticleView(*context.camera);
        view.lighting = particles_render::MakeParticleLighting(*context.scene, context.camera->position);
        self->pass.Prepare(view, &self->draw, 1, context.frame_index);
        self->pass.AddToGraph(context.graph, targets, accum);
    }
};

void SceneFill(Gpu* gpu, const renderer::RenderSettings& settings, bool quick)
{
    if (gpu->device == nullptr)
    {
        out::Print("fill: no device\n");
        return;
    }
    rhi::Device* device = gpu->device.Get();
    jobs::Scheduler::Config sc;
    sc.participants = 1;
    sc.pin = false;
    jobs::Scheduler scheduler(sc);
    rhi::TextureDesc td;
    td.width = quick ? 192 : 1920;
    td.height = quick ? 108 : 1080;
    td.format = rhi::Format::RGBA8_SRGB;
    td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
    const rhi::TextureHandle target = device->CreateTexture(td);
    {
        renderer::SceneFrame frame;
        renderer::RenderScene scene{renderer::RenderSceneDesc{}};
        Fill fill;
        renderer::SceneFrameSetup setup;
        setup.initial_settings = &settings;
        setup.device = device;
        setup.max_objects = 8;
        setup.max_lights = 8;
        setup.scheduler = &scheduler;
        if (!target.IsValid() || !frame.Create(setup) || fill.pass.Init(nullptr, device) != particles::Status::Ok)
        {
            gpu->Check(false, "fill: could not make the frame");
        }
        else
        {
            renderer::SceneFrameCompose compose;
            compose.after_lighting = &Fill::Compose;
            compose.user = &fill;
            frame.SetCompose(compose);
            renderer::Camera camera = renderer::MakeLookAtCamera(Vec3(0.0f, 0.0f, 10.0f), Vec3(0.0f, 0.0f, 0.0f),
                                                                 Vec3(0.0f, 1.0f, 0.0f));
            camera.aspect = 16.0f / 9.0f;
            renderer::FrameTarget ft;
            ft.texture = target;
            ft.width = td.width;
            ft.height = td.height;
            ft.format = td.format;
            ft.initial = rhi::ResourceState::Undefined;
            ft.final_state = rhi::ResourceState::CopySrc;
            const u32 frames = quick ? 3 : 200;
            const u32 counts[4] = {0, 1, 10, 100};
            f64 base = 0.0;
            for (const u32 layers : counts)
            {
                Burst burst(layers > 0 ? layers : 1, 1, particles::SimulationChoice::Cpu, nullptr, nullptr);
                particles::EmitterDesc look = *burst.world.Description(burst.handles[0]);
                look.size = {60.0f, 60.0f};
                look.speed = {0.0f, 0.0f};
                look.colour_min = {0.3f, 0.5f, 0.8f, 0.05f};
                look.colour_max = look.colour_min;
                look.force_count = 0;
                look.seed = 1;
                particles::ParticleWorld world(PbConfig(particles::SimulationChoice::Cpu), nullptr);
                particles::ParticleHandle h;
                if (world.Create(look, particles::EmitterOptions(), &h) != particles::Status::Ok)
                {
                    gpu->Check(false, "fill: could not make the emitter");
                    break;
                }
                world.Update(kFrame);
                world.Update(kFrame);
                fill.draw = particles_render::ParticleDraw();
                fill.draw.desc = world.Description(h);
                fill.draw.blend = particles::BlendMode::Alpha;
                fill.draw.cpu = &world.State(h)->buffer;
                fill.layers = layers;
                renderer::FrameStatus status = renderer::FrameStatus::Ok;
                for (u32 i = 0; i < 10 && status == renderer::FrameStatus::Ok; ++i)  // warm up
                {
                    status = frame.Render(&scene, &camera, &ft);
                    ft.initial = rhi::ResourceState::CopySrc;
                }
                device->WaitIdle();
                const f64 t0 = NowMs();
                for (u32 i = 0; i < frames && status == renderer::FrameStatus::Ok; ++i)
                {
                    status = frame.Render(&scene, &camera, &ft);
                }
                device->WaitIdle();
                const f64 ms = (NowMs() - t0) / frames;
                base = layers == 0 ? ms : base;
                const u32 drawn = layers > 0 ? fill.pass.Stats().instances : 0u;
                gpu->Check(status == renderer::FrameStatus::Ok && drawn == layers, "fill: the frames");
                out::Print("fill: %ux%u %3u layers (%u drawn) %8.3f ms a frame, %+8.3f ms over none\n", td.width,
                           td.height, layers, drawn, ms, ms - base);
            }
        }
        device->WaitIdle();
        frame.Destroy();
    }
    if (target.IsValid())
    {
        device->DestroyTexture(target);
    }
}

// The cost of moving a running effect from one simulator to the other: the newest steps are computed again.
void SceneSwitch(Gpu* gpu, bool quick)
{
    if (gpu->device == nullptr)
    {
        out::Print("switch: no device\n");
        return;
    }
    if (!gpu->NewBackend())
    {
        gpu->Check(false, "switch: no gpu backend");
        return;
    }
    const u32 per_emitter = quick ? 100 : 100000 / kEmitters;
    particles::ParticleConfig config = PbConfig(particles::SimulationChoice::Cpu);
    particles::ParticleWorld world(config, nullptr);
    Vector<particles::ParticleHandle> handles;
    const auto all_on = [&](particles::SimulatorKind simulator)
    {
        bool on = handles.Size() == kEmitters;
        for (const particles::ParticleHandle h : handles)
        {
            on = on && world.Simulator(h) == simulator;
        }
        return on;
    };
    world.KeepHistory();
    world.SetGpuBackend(gpu->backend.Get());
    for (u32 i = 0; i < kEmitters; ++i)
    {
        particles::EmitterDesc d = Ballistic(per_emitter, 2.0f, static_cast<f32>(per_emitter) * 0.5f);
        d.seed = i + 1;
        particles::ParticleHandle h;
        if (world.Create(d, particles::EmitterOptions(), &h) != particles::Status::Ok)
        {
            gpu->Check(false, "switch: could not make the emitters");
            return;
        }
        handles.Push(h);
    }
    for (u32 i = 0; i < 180; ++i)
    {
        world.Update(kFrame);
    }
    config.simulation = particles::SimulationChoice::Auto;
    f64 t0 = NowMs();
    world.ApplyConfig(config);
    const u32 steps = gpu->backend->PendingSteps();
    gpu->Run([&](rhi::CommandList* list) { gpu->backend->Record(list); });
    const f64 to_gpu = NowMs() - t0;
    gpu->Check(all_on(particles::SimulatorKind::Gpu), "switch: not every emitter moved to the gpu");
    for (u32 i = 0; i < 180; ++i)
    {
        world.Update(kFrame);
    }
    gpu->Run([&](rhi::CommandList* list) { gpu->backend->Record(list); });
    config.simulation = particles::SimulationChoice::Cpu;
    t0 = NowMs();
    world.ApplyConfig(config);
    const f64 to_cpu = NowMs() - t0;
    gpu->Check(all_on(particles::SimulatorKind::Cpu), "switch: not every emitter came back");
    out::Print("switch: %u emitters, %u particles, 2 s of life: to the gpu %.2f ms (%u steps replayed), back to the "
               "cpu %.2f ms (one thread)\n",
               kEmitters, per_emitter * kEmitters, to_gpu, steps, to_cpu);
}

void SceneMemory(Gpu* gpu)
{
    const u32 capacity = 100000;
    const u32 trails[2] = {0, 16};
    for (const u32 points : trails)
    {
        particles::ParticleBuffer buffer;
        if (particles::ParticleBuffer::Create(capacity, &buffer, points) != particles::Status::Ok)
        {
            continue;
        }
        const usize bytes = (buffer.position_x.Size() * 17 + buffer.ticks.Size() + buffer.trail_x.Size() * 3) *
                                sizeof(u32) +
                            buffer.flags.Size();
        out::Print("memory: cpu %2u trail points %6.1f bytes a particle\n", points, static_cast<f64>(bytes) / capacity);
        particles_render::GpuParticleLayout layout;
        if (gpu->device != nullptr &&
            particles_render::GpuParticleLayout::Make(capacity, gpu->device->Caps().min_storage_buffer_offset_alignment,
                                                      &layout, points) == particles::Status::Ok)
        {
            out::Print("memory: gpu %2u trail points %6.1f bytes a particle\n", points,
                       static_cast<f64>(layout.total_bytes) / capacity);
        }
    }
}

const char kUsage[] = "usage: particles_bench [--scene sim|sort|fill|switch|memory|all] [--quick]\n";

}  // namespace

int main(int argc, char** argv)
{
    ::vse::rhi::RegisterCompiledBackends();
    const debug::ProgramDebugSetup debug_setup = debug::StartProgramDebugging(argc, argv);
    debug::RunCrashTest(debug_setup.crash_test);
    demo::DemoSettings demo_settings;
    if (!demo_settings.Begin("particles_bench", kUsage, argc, argv))
    {
        return 2;
    }
    static const Array<os::CommandLineOption, 5> kOptions = {
        os::CommandLineOption{"scene", true}, os::CommandLineOption{"quick", false},
        os::CommandLineOption{"help", false}, debug::kCrashHandlerOption, debug::kCrashTestOption};
    const os::CommandLine<HeapAllocator> line(HeapAllocator::Default(), demo_settings.RestCount(),
                                              demo_settings.RestArgs(),
                                              Span<const os::CommandLineOption>(kOptions.Data(), kOptions.Size()));
    if (line.HasFlag("help"))
    {
        out::Print("%s", kUsage);
        return 0;
    }
    StringView scene("all");
    line.TryGetOption("scene", scene);
    const bool all = scene == StringView("all");
    if (!line.Ok() || line.ArgCount() != 0 ||
        !(all || scene == StringView("sim") || scene == StringView("sort") || scene == StringView("fill") ||
          scene == StringView("switch") || scene == StringView("memory")))
    {
        out::PrintError("%s", kUsage);
        return 2;
    }
    const int finished = demo_settings.Finish();
    if (finished >= 0)
    {
        return finished;
    }
    demo_settings.ReadEffective();
    const renderer::RenderSettings settings = renderer::RenderSettingsFromSnapshot(demo_settings.GetRegistry(),
                                                                                   *demo_settings.Get().Snapshot());
    const bool quick = line.HasFlag("quick");

    Gpu gpu;
    rhi::DeviceCreateInfo base;
    demo_settings.FillDeviceCreateInfo(&base);
    Array<char, 64> adapter;
    rhi::DeviceCreateInfo info;
    renderer::MakeDeviceCreateInfo(settings, base, adapter.Data(), &info);
    gpu.device = rhi::CreateDevice(info);
    if (gpu.device == nullptr || !gpu.device->Caps().compute)
    {
        out::Print("particles_bench: no device with compute shaders: the GPU rows are left out\n");
        gpu.device.Reset();
    }
    if (all || scene == StringView("sim"))
    {
        SceneSim(&gpu, quick);
    }
    if (all || scene == StringView("sort"))
    {
        SceneSort(&gpu, quick);
    }
    if (all || scene == StringView("fill"))
    {
        SceneFill(&gpu, settings, quick);
    }
    if (all || scene == StringView("switch"))
    {
        SceneSwitch(&gpu, quick);
    }
    if (all || scene == StringView("memory"))
    {
        SceneMemory(&gpu);
    }
    gpu.backend.Reset();
    if (gpu.failures > 0)
    {
        out::PrintError("particles_bench: %u failures\n", gpu.failures);
        return 1;
    }
    out::Print("particles_bench: done\n");
    return 0;
}
