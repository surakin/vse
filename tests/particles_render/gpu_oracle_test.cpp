// The GPU particle step against the CPU reference: the same scenes run on both, and the particles are compared by spawn
// index. The scenes with only `+ - *` in them must agree to the bit; those with a square root or a division within a
// small tolerance. Each case runs on every GPU backend that has the
// particle shaders (it skips without one).
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "backend_fixture.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "os/os.h"
#include "particles/particle_cpu.h"
#include "particles/particle_types.h"
#include "os/os.h"
#include "particles/particle_sort.h"
#include "particles_render/gpu_particle_simulator.h"
#include "particles_render/gpu_particle_sort.h"
#include "particles_render/gpu_world_backend.h"
#include "particles/particle_world.h"
#include "particles_render/particle_pass.h"
#include "particles_render/terrain_collision.h"
#include "renderer/device_resources.h"
#include "rhi/device_host.h"
#include "rhi/rhi.h"

using namespace vse;
using namespace vse::particles_render;
using particles::Status;

namespace
{

struct OracleDevice
{
    gpu_test::BackendValidation validation;
    rhi::DevicePtr device;
    explicit OracleDevice(rhi::Backend backend) : validation(backend) { device = gpu_test::CreateTestDevice(backend); }
    ~OracleDevice()
    {
        if (device != nullptr)
        {
            device->WaitIdle();
        }
    }
};

struct OracleRun
{
    Vector<u32> words;  // the whole ring
    GpuParticleLayout layout;
    u32 first_index = 0;  // the oldest index of the window
    u32 next_index = 0;
    u32 capacity = 0;
    particles::CpuEmitterState cpu;
    u64 spawned = 0;
    Vector<u32> gpu_order;  // the sorted spawn indices, when a sort view was given
};

constexpr u32 kOracleSteps = 120;  // two simulated seconds

particles::StepParams OracleStepParams()
{
    particles::StepParams sp;
    sp.gravity = Vec3(0.0f, -9.8f, 0.0f);
    sp.emitter_position = Vec3(1.0f, 2.0f, 3.0f);
    sp.emitter_velocity = Vec3(0.5f, 0.25f, -0.5f);
    return sp;
}

// Runs the recorded steps from an empty ring and reads the ring back.
bool OracleDispatch(rhi::Device* device, const GpuParticleSimulator& sim, GpuParticleBuffer& buffer,
                    const Vector<SpawnRecord>& records, const GpuStepInputs& inputs, Vector<u32>* words)
{
    // The ring starts as zeros, so two runs of one scene compare byte for byte.
    Vector<u32> zeros;
    zeros.Resize(static_cast<usize>(buffer.Layout().total_bytes / 4));
    MemSet(zeros.Data(), 0, zeros.Size() * 4);
    if (!device->UploadBuffer(buffer.Storage(), 0, zeros.Data(), zeros.Size() * 4).ok)
    {
        return false;
    }
    device->BeginFrame();
    rhi::CommandList* list = device->CreateCommandList();
    list->Begin();
    list->Barrier(buffer.Storage(), rhi::ResourceState::Undefined, rhi::ResourceState::CopyDst);
    rhi::ResourceState state = rhi::ResourceState::CopyDst;
    for (usize k = 0; k < records.Size(); ++k)
    {
        if (sim.Record(list, buffer, records[k], inputs, state))
        {
            state = rhi::ResourceState::ShaderWrite;
        }
    }
    list->Barrier(buffer.Storage(), state, rhi::ResourceState::CopySrc);
    list->End();
    rhi::CommandList* lists[] = {list};
    if (device->Submit(lists, 1) == 0)
    {
        return false;
    }
    device->EndFrame();
    device->WaitIdle();
    words->Resize(zeros.Size());
    return device->ReadbackBuffer(buffer.Storage(), 0, words->Data(), words->Size() * 4);
}

GpuStepInputs OracleInputs(const particles::StepParams& sp)
{
    GpuStepInputs inputs;
    inputs.gravity[0] = sp.gravity.x;
    inputs.gravity[1] = sp.gravity.y;
    inputs.gravity[2] = sp.gravity.z;
    inputs.emitter_position[0] = sp.emitter_position.x;
    inputs.emitter_position[1] = sp.emitter_position.y;
    inputs.emitter_position[2] = sp.emitter_position.z;
    inputs.emitter_velocity[0] = sp.emitter_velocity.x;
    inputs.emitter_velocity[1] = sp.emitter_velocity.y;
    inputs.emitter_velocity[2] = sp.emitter_velocity.z;
    return inputs;
}

// A depth image the scene hits: the texture (R32_Float, in the shader-read state), its camera and the thickness.
struct OracleDepth
{
    rhi::TextureHandle texture;
    GpuDepthView view;
    f32 thickness = 0.6f;
};

// Runs the scene on the CPU, feeding the spawn counts of each CPU step to the GPU plan, and reads the ring back.
bool OracleRunScene(rhi::Device* device, const particles::EmitterDesc& desc, u32 steps, OracleRun* out,
                    const particles::AnalyticCollision* analytic = nullptr,
                    const particles::SortView* sort_view = nullptr, const TerrainCollision* terrain = nullptr,
                    const OracleDepth* depth = nullptr)
{
    particles::StepParams sp = OracleStepParams();
    sp.planes = analytic;
    sp.world = terrain;
    if (particles::CpuEmitterState::Create(desc, &out->cpu) != Status::Ok)
    {
        return false;
    }
    GpuSimParams params;
    if (MakeGpuSimParams(desc, analytic, terrain != nullptr ? &terrain->Collider() : nullptr, &params) != Status::Ok)
    {
        return false;
    }
    GpuParticleSimulator sim;
    if (sim.Init(nullptr, device) != Status::Ok)
    {
        return false;
    }
    GpuParticleBufferConfig config;
    config.capacity = desc.capacity;
    config.seed = desc.seed;
    config.steps_per_second = sp.steps_per_second;
    config.lifetime_max = desc.lifetime.max;
    config.max_per_emitter = particles::kMaxEmitterParticles;
    config.trail = desc.trail;
    GpuParticleBuffer buffer;
    if (buffer.Init(nullptr, device, config) != Status::Ok ||
        buffer.SetSimulation(&sim, params, terrain != nullptr ? terrain->Texture() : renderer::GpuTexturePtr()) !=
            Status::Ok)
    {
        return false;
    }
    out->layout = buffer.Layout();
    out->capacity = desc.capacity;
    GpuStepInputs inputs = OracleInputs(sp);
    if (depth != nullptr)
    {
        inputs.depth = depth->texture;
        inputs.depth_view = depth->view;
        params.depth = 1;
        params.depth_thickness = depth->thickness;
        if (buffer.SetSimulation(&sim, params, terrain != nullptr ? terrain->Texture() : renderer::GpuTexturePtr()) !=
            Status::Ok)
        {
            return false;
        }
    }
    Vector<SpawnRecord> records;
    for (u32 k = 0; k < steps; ++k)
    {
        const u64 before = out->cpu.stats.spawned;
        particles::StepEmitter(&out->cpu, desc, sp);
        const u32 want = static_cast<u32>(out->cpu.stats.spawned - before);
        SpawnRecord record;
        buffer.PlanStep(want, &record);
        records.Push(record);
        out->first_index = record.window_first_index;
    }
    out->next_index = buffer.NextIndex();
    out->spawned = out->cpu.stats.spawned;
    if (!OracleDispatch(device, sim, buffer, records, inputs, &out->words))
    {
        return false;
    }
    if (sort_view == nullptr)
    {
        return true;
    }
    GpuParticleSort sorter;
    if (sorter.Init(nullptr, device, &buffer) != Status::Ok)
    {
        return false;
    }
    device->BeginFrame();
    rhi::CommandList* list = device->CreateCommandList();
    list->Begin();
    if (!sorter.Record(list, records[records.Size() - 1], *sort_view, rhi::ResourceState::CopySrc))
    {
        return false;
    }
    list->Barrier(sorter.Indices(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::CopySrc);
    list->End();
    rhi::CommandList* lists[] = {list};
    if (device->Submit(lists, 1) == 0)
    {
        return false;
    }
    device->EndFrame();
    device->WaitIdle();
    out->gpu_order.Resize(records[records.Size() - 1].window_count);
    return device->ReadbackBuffer(sorter.Indices(), 0, out->gpu_order.Data(), out->gpu_order.Size() * 4);
}

f32 OracleFloat(const OracleRun& run, GpuParticleArray array, u32 slot)
{
    const u32 bits = run.words[static_cast<usize>(run.layout.offset[static_cast<u32>(array)] / 4) + slot];
    f32 value = 0.0f;
    MemCopy(&value, &bits, sizeof(value));
    return value;
}

u32 OracleWord(const OracleRun& run, GpuParticleArray array, u32 slot)
{
    return run.words[static_cast<usize>(run.layout.offset[static_cast<u32>(array)] / 4) + slot];
}

struct OracleDiff
{
    u32 cpu_alive = 0;
    u32 gpu_alive = 0;
    u32 compared = 0;
    f32 max_position = 0.0f;
    f32 max_velocity = 0.0f;
    bool bit_equal = true;
    bool ages_equal = true;
    bool flags_equal = true;
};

OracleDiff OracleCompare(const OracleRun& run)
{
    OracleDiff d;
    const particles::ParticleBuffer& b = run.cpu.buffer;
    for (u32 i = 0; i < b.count; ++i)
    {
        const u32 s = b.Slot(i);
        if ((b.flags[s] & particles::kParticleDead) != 0)
        {
            continue;
        }
        ++d.cpu_alive;
    }
    for (u32 index = run.first_index; index != run.next_index; ++index)
    {
        if ((OracleWord(run, GpuParticleArray::Flags, index % run.capacity) & particles::kParticleDead) == 0)
        {
            ++d.gpu_alive;
        }
    }
    for (u32 i = 0; i < b.count; ++i)
    {
        const u32 s = b.Slot(i);
        if ((b.flags[s] & particles::kParticleDead) != 0)
        {
            continue;
        }
        const u32 g = b.spawn_index[s] % run.capacity;
        ++d.compared;
        const f32 cpu_p[3] = {b.position_x[s], b.position_y[s], b.position_z[s]};
        const f32 cpu_v[3] = {b.velocity_x[s], b.velocity_y[s], b.velocity_z[s]};
        const GpuParticleArray pa[3] = {GpuParticleArray::PositionX, GpuParticleArray::PositionY,
                                        GpuParticleArray::PositionZ};
        const GpuParticleArray va[3] = {GpuParticleArray::VelocityX, GpuParticleArray::VelocityY,
                                        GpuParticleArray::VelocityZ};
        for (u32 k = 0; k < 3; ++k)
        {
            const f32 gp = OracleFloat(run, pa[k], g);
            const f32 gv = OracleFloat(run, va[k], g);
            d.max_position = FMax(d.max_position, Abs(gp - cpu_p[k]));
            d.max_velocity = FMax(d.max_velocity, Abs(gv - cpu_v[k]));
            if (gp != cpu_p[k] || gv != cpu_v[k])
            {
                d.bit_equal = false;
            }
        }
        if ((OracleWord(run, GpuParticleArray::Flags, g) & 3u) != (static_cast<u32>(b.flags[s]) & 3u))
        {
            d.flags_equal = false;
        }
        if (OracleFloat(run, GpuParticleArray::Age, g) != b.age[s] ||
            OracleFloat(run, GpuParticleArray::Lifetime, g) != b.lifetime[s] ||
            OracleWord(run, GpuParticleArray::SpawnIndex, g) != b.spawn_index[s])
        {
            d.ages_equal = false;
        }
    }
    return d;
}

particles::EmitterDesc OracleBase()
{
    particles::EmitterDesc d;
    d.capacity = 6000;
    d.seed = 1234;
    d.lifetime = {0.8f, 1.6f};
    d.spawn.rate = 400.0f;
    d.speed = {2.0f, 4.0f};
    d.size = {0.05f, 0.2f};
    d.angular_velocity = {-1.0f, 1.0f};
    d.start_rotation = {0.0f, 3.0f};
    return d;
}

particles::ForceDesc OracleForce(particles::ForceKind kind)
{
    particles::ForceDesc f;
    f.kind = kind;
    return f;
}

}  // namespace

TEST_CASE("GPU step: the exact scene is the CPU's bits", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        // Edge shape, no spread, forces of `+ - *` only: gravity, a wind (table sine) and linear drag (no division: a
        // curve divides).
        particles::EmitterDesc d = OracleBase();
        d.shape.kind = particles::ShapeKind::Edge;
        d.shape.extent = Vec3(1.5f, 0.0f, 0.0f);
        d.inherit_velocity = 1.0f;
        d.speed = {0.0f, 0.0f};
        d.force_count = 3;
        d.forces[0] = OracleForce(particles::ForceKind::Gravity);
        d.forces[0].vector = Vec3(0.0f, -2.0f, 0.5f);
        d.forces[1] = OracleForce(particles::ForceKind::Wind);
        d.forces[1].vector = Vec3(1.0f, 0.0f, -1.0f);
        d.forces[1].strength = 0.5f;
        d.forces[1].rate = 0.3f;
        d.forces[1].frequency = 0.7f;
        d.forces[2] = OracleForce(particles::ForceKind::Drag);
        d.forces[2].strength = 0.4f;
        REQUIRE(d.Validate() == Status::Ok);
        OracleRun run;
        REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run));
        const OracleDiff diff = OracleCompare(run);
        CHECK(diff.cpu_alive > 100);
        CHECK(diff.gpu_alive == diff.cpu_alive);
        CHECK(diff.compared == diff.cpu_alive);
        CHECK(diff.ages_equal);
        CHECK(diff.max_position == 0.0f);
        CHECK(diff.max_velocity == 0.0f);
        CHECK(diff.bit_equal);
    }
}

TEST_CASE("GPU world: an emitter moved to the GPU mid-run holds the CPU world's particles", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        rhi::Device* device = od.device.Get();
        particles::EmitterDesc d = OracleBase();
        d.force_count = 1;
        d.forces[0] = OracleForce(particles::ForceKind::Gravity);
        particles::ParticleConfig cfg;
        constexpr u64 kFrame = 16666667;
        particles::ParticleWorld reference(cfg, nullptr);
        particles::ParticleHandle r;
        REQUIRE(reference.Create(d, particles::EmitterOptions(), &r) == Status::Ok);
        GpuWorldBackend backend;
        REQUIRE(backend.Init(nullptr, device) == Status::Ok);
        cfg.simulation = particles::SimulationChoice::Cpu;
        particles::ParticleWorld world(cfg, nullptr);
        world.SetGpuBackend(&backend);
        particles::ParticleHandle h;
        REQUIRE(world.Create(d, particles::EmitterOptions(), &h) == Status::Ok);
        for (u32 frame = 0; frame < 120; ++frame)
        {
            if (frame == 60)
            {
                cfg.simulation = particles::SimulationChoice::Auto;
                world.ApplyConfig(cfg);
                REQUIRE(world.Simulator(h) == particles::SimulatorKind::Gpu);
            }
            const Vec3 at(static_cast<f32>(frame) * 0.05f, 0.0f, 0.0f);
            REQUIRE(world.SetTransform(h, at, Vec3(3.0f, 0.0f, 0.0f)) == Status::Ok);
            REQUIRE(reference.SetTransform(r, at, Vec3(3.0f, 0.0f, 0.0f)) == Status::Ok);
            world.Update(kFrame);
            reference.Update(kFrame);
        }
        const GpuParticleBuffer* buffer = backend.Buffer(0);
        REQUIRE(buffer != nullptr);
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        CHECK(backend.Record(list) > 60);
        list->Barrier(buffer->Storage(), *backend.RingState(0), rhi::ResourceState::CopySrc);
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
        device->EndFrame();
        device->WaitIdle();
        OracleRun run;
        run.layout = buffer->Layout();
        run.capacity = d.capacity;
        run.words.Resize(static_cast<usize>(run.layout.total_bytes / 4));
        REQUIRE(device->ReadbackBuffer(buffer->Storage(), 0, run.words.Data(), run.words.Size() * 4));
        const particles::ParticleBuffer& b = reference.State(r)->buffer;
        u32 compared = 0;
        u32 wrong = 0;
        for (u32 i = 0; i < b.count; ++i)
        {
            const u32 s = b.Slot(i);
            if ((b.flags[s] & particles::kParticleDead) != 0)
            {
                continue;
            }
            const u32 g = b.spawn_index[s] % d.capacity;
            ++compared;
            const f32 dx = OracleFloat(run, GpuParticleArray::PositionX, g) - b.position_x[s];
            const f32 dy = OracleFloat(run, GpuParticleArray::PositionY, g) - b.position_y[s];
            const f32 dz = OracleFloat(run, GpuParticleArray::PositionZ, g) - b.position_z[s];
            wrong += (Abs(dx) > 1.0e-3f || Abs(dy) > 1.0e-3f || Abs(dz) > 1.0e-3f ||
                      Abs(OracleFloat(run, GpuParticleArray::Age, g) - b.age[s]) > 1.0e-5f ||
                      (OracleWord(run, GpuParticleArray::Flags, g) & particles::kParticleDead) != 0)
                         ? 1
                         : 0;
        }
        CHECK(compared > 100);
        CHECK(wrong == 0);
        CHECK(buffer->NextIndex() == reference.State(r)->next_index);
    }
}

TEST_CASE("GPU step: a trail's counters and positions are the CPU's bits", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        particles::EmitterDesc d = OracleBase();
        d.shape.kind = particles::ShapeKind::Edge;
        d.shape.extent = Vec3(1.5f, 0.0f, 0.0f);
        d.speed = {0.0f, 0.0f};
        d.inherit_velocity = 1.0f;
        d.force_count = 1;
        d.forces[0] = OracleForce(particles::ForceKind::Gravity);
        d.trail.points = 6;
        d.trail.step = 0.05f;
        REQUIRE(d.Validate() == Status::Ok);
        OracleRun run;
        REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run));
        const particles::ParticleBuffer& b = run.cpu.buffer;
        const u32 stride = static_cast<u32>(run.layout.array_bytes / 4);
        u32 compared = 0;
        u32 wrong = 0;
        u32 wrapped = 0;
        for (u32 i = 0; i < b.count; ++i)
        {
            const u32 s = b.Slot(i);
            if ((b.flags[s] & particles::kParticleDead) != 0)
            {
                continue;
            }
            const u32 g = b.spawn_index[s] % run.capacity;
            const u32 newest = b.ticks[s] / b.trail_stride;
            const u32 kept = newest < 6 ? newest + 1 : 6;
            wrapped += newest >= 6 ? 1 : 0;
            ++compared;
            wrong += run.words[static_cast<usize>(kGpuTrailTicks) * stride + g] != b.ticks[s] ? 1 : 0;
            for (u32 k = newest + 1 - kept; k <= newest; ++k)
            {
                const f32* samples[3] = {b.trail_x.Data(), b.trail_y.Data(), b.trail_z.Data()};
                for (u32 c = 0; c < 3; ++c)
                {
                    const u32 word = run.words[static_cast<usize>(kGpuTrailFirst + 3 * (k % 6) + c) * stride + g];
                    u32 cpu_word = 0;
                    MemCopy(&cpu_word, &samples[c][static_cast<usize>(k % 6) * b.capacity + s], 4);
                    wrong += word != cpu_word ? 1 : 0;
                }
            }
        }
        CHECK(compared > 100);
        CHECK(wrapped > 50);
        CHECK(wrong == 0);
    }
}

TEST_CASE("GPU step: the scenes with roots and divisions agree within the tolerance", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        constexpr f32 kTolerance = 1.0e-4f;

        SECTION("fountain: a cone, spread, gravity")
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Cone;
            d.shape.angle = 0.3f;
            d.shape.radius = 0.2f;
            d.spread = 0.2f;
            d.speed = {5.0f, 7.0f};
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Gravity);
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run));
            const OracleDiff diff = OracleCompare(run);
            CHECK(diff.cpu_alive > 100);
            CHECK(diff.gpu_alive == diff.cpu_alive);
            CHECK(diff.ages_equal);
            CHECK(diff.max_position < kTolerance);
            CHECK(diff.max_velocity < kTolerance);
        }
        SECTION("burst: a sphere, drag with a square term")
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Sphere;
            d.spawn.rate = 0.0f;
            d.spawn.burst_count = 1;
            d.spawn.bursts[0].time = 0.0f;
            d.spawn.bursts[0].count = 1500;
            d.speed = {1.0f, 6.0f};
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Drag);
            d.forces[0].strength = 0.2f;
            d.forces[0].quadratic = 0.5f;
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, 40, &run));
            const OracleDiff diff = OracleCompare(run);
            CHECK(diff.cpu_alive > 100);
            CHECK(diff.gpu_alive == diff.cpu_alive);
            CHECK(diff.ages_equal);
            CHECK(diff.max_position < kTolerance);
            CHECK(diff.max_velocity < kTolerance);
        }
        SECTION("sparks: the surface of a box, a radial push, local space")
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Box;
            d.shape.surface_only = true;
            d.space = particles::SimulationSpace::Local;
            d.speed = {0.5f, 1.5f};
            d.spread = 0.6f;
            d.force_count = 2;
            d.forces[0] = OracleForce(particles::ForceKind::Radial);
            d.forces[0].strength = 3.0f;
            d.forces[0].radius = 4.0f;
            d.forces[1] = OracleForce(particles::ForceKind::Attractor);
            d.forces[1].origin = Vec3(0.0f, 1.0f, 0.0f);
            d.forces[1].strength = 2.0f;
            d.forces[1].radius = 2.0f;
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run));
            const OracleDiff diff = OracleCompare(run);
            CHECK(diff.cpu_alive > 100);
            CHECK(diff.gpu_alive == diff.cpu_alive);
            CHECK(diff.ages_equal);
            CHECK(diff.max_position < kTolerance);
            CHECK(diff.max_velocity < kTolerance);
        }
        SECTION("smoke: a disc and curl noise")
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Disc;
            d.shape.radius = 0.5f;
            d.speed = {0.5f, 1.0f};
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Noise);
            d.forces[0].strength = 2.0f;
            d.forces[0].frequency = 0.8f;
            d.forces[0].vector = Vec3(0.1f, 0.2f, 0.0f);
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run));
            const OracleDiff diff = OracleCompare(run);
            CHECK(diff.cpu_alive > 100);
            CHECK(diff.gpu_alive == diff.cpu_alive);
            CHECK(diff.ages_equal);
            CHECK(diff.max_position < kTolerance);
            CHECK(diff.max_velocity < kTolerance);
        }
        SECTION("whirl: a vortex, the speed and rotation curves")
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Disc;
            d.shape.radius = 0.5f;
            d.speed = {0.5f, 1.0f};
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Vortex);
            d.forces[0].vector = Vec3(0.0f, 1.0f, 0.0f);
            d.forces[0].strength = 1.5f;
            d.forces[0].rate = 2.0f;
            d.forces[0].radius = 3.0f;
            REQUIRE(d.speed_over_life.Add(0.0f, 1.0f) == Status::Ok);
            REQUIRE(d.speed_over_life.Add(1.0f, 0.5f) == Status::Ok);
            REQUIRE(d.rotation_over_life.Add(0.0f, 1.0f) == Status::Ok);
            REQUIRE(d.rotation_over_life.Add(1.0f, 2.0f) == Status::Ok);
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run));
            const OracleDiff diff = OracleCompare(run);
            CHECK(diff.cpu_alive > 100);
            CHECK(diff.gpu_alive == diff.cpu_alive);
            CHECK(diff.ages_equal);
            CHECK(diff.max_position < kTolerance);
            CHECK(diff.max_velocity < kTolerance);
        }
    }
}

TEST_CASE("GPU step: one scene twice on one device gives the same bytes", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        particles::EmitterDesc d = OracleBase();
        d.shape.kind = particles::ShapeKind::Hemisphere;
        d.spread = 0.3f;
        d.force_count = 1;
        d.forces[0] = OracleForce(particles::ForceKind::Noise);
        OracleRun a;
        OracleRun b;
        REQUIRE(OracleRunScene(od.device.Get(), d, 90, &a));
        REQUIRE(OracleRunScene(od.device.Get(), d, 90, &b));
        REQUIRE(a.words.Size() == b.words.Size());
        CHECK(MemCompare(a.words.Data(), b.words.Data(), a.words.Size() * 4) == 0);
    }
}

TEST_CASE("GPU step: a device reset rebuilds the objects and a replay reproduces the particles",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        gpu_test::BackendValidation validation(api);
        renderer::DeviceResources registry;
        char adapter[rhi::kAdapterIdBytes] = {};  // outlives the host, which is given it again
        rhi::DeviceHost host;
        host.AddObserver(&registry, 0);
        rhi::DeviceCreateInfo info;
        info.backend = api;
        info.validation = rhi::ValidationSetting::On;
        info.pipeline_cache = false;
        if (!host.Create(info, rhi::SwapchainDesc{}))
        {
            SKIP("no suitable device");
        }
        // Bytes are compared between devices of one adapter only: when the GPU cannot be opened for a moment the choice
        // falls back to another (WARP on Windows), whose rounding differs.
        MemCopy(adapter, host.GetDevice()->Adapter().id, sizeof(adapter));
        info.adapter = adapter;
        particles::EmitterDesc d = OracleBase();
        d.shape.kind = particles::ShapeKind::Sphere;
        d.force_count = 1;
        d.forces[0] = OracleForce(particles::ForceKind::Gravity);
        const particles::StepParams sp = OracleStepParams();
        particles::CpuEmitterState cpu;
        REQUIRE(particles::CpuEmitterState::Create(d, &cpu) == Status::Ok);
        GpuSimParams params;
        REQUIRE(MakeGpuSimParams(d, nullptr, nullptr, &params) == Status::Ok);
        GpuParticleSimulator sim;
        REQUIRE(sim.Init(&registry, host.GetDevice()) == Status::Ok);
        GpuParticleBufferConfig config;
        config.capacity = d.capacity;
        config.seed = d.seed;
        config.lifetime_max = d.lifetime.max;
        GpuParticleBuffer buffer;
        REQUIRE(buffer.Init(&registry, host.GetDevice(), config) == Status::Ok);
        REQUIRE(buffer.SetSimulation(&sim, params) == Status::Ok);
        GpuParticleSort sorter;
        REQUIRE(sorter.Init(&registry, host.GetDevice(), &buffer) == Status::Ok);
        const rhi::ResourceCounts before = host.GetDevice()->Resources();
        Vector<SpawnRecord> records;
        for (u32 k = 0; k < 60; ++k)
        {
            const u64 spawned = cpu.stats.spawned;
            particles::StepEmitter(&cpu, d, sp);
            SpawnRecord record;
            buffer.PlanStep(static_cast<u32>(cpu.stats.spawned - spawned), &record);
            records.Push(record);
        }
        const GpuStepInputs inputs = OracleInputs(sp);
        OracleRun first;
        first.layout = buffer.Layout();
        REQUIRE(OracleDispatch(host.GetDevice(), sim, buffer, records, inputs, &first.words));

        for (u32 round = 0; round < 2; ++round)
        {
            // With the adapter pinned there is no fallback, and a loaded machine can refuse the GPU for a moment.
            bool recreated = host.Recreate(info, rhi::SwapchainDesc{});
            for (u32 attempt = 0; !recreated && attempt < 50; ++attempt)
            {
                os::SleepNanos(100000000);
                recreated = host.Recreate(info, rhi::SwapchainDesc{});
            }
            REQUIRE(recreated);
            REQUIRE(MemCompare(host.GetDevice()->Adapter().id, adapter, sizeof(adapter)) == 0);
            CHECK(sim.Live());
            CHECK(buffer.Live());
            CHECK(sorter.Live());
            CHECK(buffer.NeedsReplay());
            const rhi::ResourceCounts now = host.GetDevice()->Resources();
            CHECK(now.buffers == before.buffers);
            CHECK(now.bind_groups == before.bind_groups);
            CHECK(now.pipelines == before.pipelines);
            CHECK(now.bind_group_layouts == before.bind_group_layouts);
            CHECK(now.shaders == before.shaders);
            // The replay: the same steps from an empty ring give the same bytes as before the reset.
            OracleRun again;
            REQUIRE(OracleDispatch(host.GetDevice(), sim, buffer, records, inputs, &again.words));
            REQUIRE(again.words.Size() == first.words.Size());
            CHECK(MemCompare(again.words.Data(), first.words.Data(), first.words.Size() * 4) == 0);
            buffer.ClearReplay();
        }
        host.GetDevice()->WaitIdle();
    }
}

TEST_CASE("GPU step: collision with the analytic set follows the CPU", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        particles::AnalyticCollision set;
        REQUIRE(set.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f) == Status::Ok);
        REQUIRE(set.AddPlane(Vec3(1.0f, 0.2f, 0.0f), -6.0f) == Status::Ok);
        REQUIRE(set.AddSphere(Vec3(1.0f, 2.0f, 3.0f), 0.8f) == Status::Ok);
        REQUIRE(set.AddBox(Vec3(-1.0f, 1.0f, 2.0f), Vec3(0.5f, 0.7f, 0.6f)) == Status::Ok);
        for (u32 response = 0; response < 3; ++response)
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Sphere;
            d.shape.radius = 1.5f;
            d.speed = {1.0f, 5.0f};
            d.lifetime = {1.5f, 3.0f};
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Gravity);
            d.collision.mode = particles::CollisionMode::Planes;
            d.collision.response = static_cast<particles::CollisionResponse>(response);
            d.collision.restitution = 0.6f;
            d.collision.friction = 0.2f;
            d.collision.radius = 0.05f;
            d.collision.lifetime_loss = 0.1f;
            REQUIRE(d.Validate() == Status::Ok);
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run, &set));
            const OracleDiff diff = OracleCompare(run);
            INFO("response " << response);
            CHECK(run.cpu.stats.collisions > 50);
            CHECK(diff.cpu_alive > 50);
            CHECK(diff.gpu_alive == diff.cpu_alive);
            CHECK(diff.flags_equal);
            CHECK(diff.ages_equal);
            CHECK(diff.max_position < 1.0e-3f);
            CHECK(diff.max_velocity < 1.0e-3f);
        }
    }
}

namespace
{

// A height map of rolling hills (`n` samples a side, R16_UNorm) as a texture that keeps its pixels.
renderer::GpuTexturePtr OracleHills(rhi::Device* device, renderer::DeviceResources* registry, u32 n)
{
    renderer::TextureImage image;
    image.desc.width = n;
    image.desc.height = n;
    image.desc.format = rhi::Format::R16_UNorm;
    image.desc.usage = rhi::TextureUsage::Sampled;
    image.pixels.Resize(static_cast<usize>(n) * n * 2);
    for (u32 z = 0; z < n; ++z)
    {
        for (u32 x = 0; x < n; ++x)
        {
            const f32 fx = static_cast<f32>(x) * 0.35f;
            const f32 fz = static_cast<f32>(z) * 0.27f;
            const f32 h = 0.5f + 0.25f * Sin(fx) + 0.2f * Cos(fz + 0.5f * fx);
            const u32 v = static_cast<u32>(h * 65535.0f);
            image.pixels[(static_cast<usize>(z) * n + x) * 2] = static_cast<byte>(v & 0xFF);
            image.pixels[(static_cast<usize>(z) * n + x) * 2 + 1] = static_cast<byte>(v >> 8);
        }
    }
    renderer::GpuTexturePtr texture = MakeShared<renderer::GpuTexture>();
    if (!texture->Create(device, Move(image), registry, "hills"))
    {
        return renderer::GpuTexturePtr();
    }
    return texture;
}

}  // namespace

TEST_CASE("GPU step: collision with a height field follows the CPU", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        constexpr u32 kSamples = 65;
        renderer::DeviceResources registry;  // a texture keeps its pixels only when it can be made again
        const renderer::GpuTexturePtr hills = OracleHills(od.device.Get(), &registry, kSamples);
        REQUIRE(hills);
        TerrainCollision terrain;
        REQUIRE(terrain.Make(hills, kSamples, kSamples, 0.5f, 0.0f, 6.0f, Vec3(-16.0f, 0.0f, -16.0f)) == Status::Ok);
        // The surface the CPU reads is the texture the GPU reads: a few probes of the height function.
        bool inside = false;
        const f32 h0 = terrain.HeightAt(0.0f, 0.0f, &inside);
        CHECK(inside);
        CHECK(h0 > 1.0f);
        CHECK(h0 < 5.0f);
        terrain.HeightAt(100.0f, 0.0f, &inside);
        CHECK_FALSE(inside);

        for (u32 response = 0; response < 3; ++response)
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Box;
            d.shape.extent = Vec3(8.0f, 0.1f, 8.0f);
            d.speed = {0.0f, 1.0f};
            d.spread = 1.0f;
            d.lifetime = {2.0f, 4.0f};
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Gravity);
            d.collision.mode = particles::CollisionMode::World;
            d.collision.response = static_cast<particles::CollisionResponse>(response);
            d.collision.restitution = 0.5f;
            d.collision.friction = 0.1f;
            d.collision.radius = 0.05f;
            d.collision.lifetime_loss = 0.05f;
            REQUIRE(d.Validate() == Status::Ok);
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, kOracleSteps, &run, nullptr, nullptr, &terrain));
            const OracleDiff diff = OracleCompare(run);
            INFO("response " << response);
            CHECK(run.cpu.stats.collisions > 50);
            CHECK(diff.cpu_alive > (response == 0 ? 10u : 50u));
            CHECK(diff.gpu_alive == diff.cpu_alive);
            CHECK(diff.flags_equal);
            CHECK(diff.ages_equal);
            CHECK(diff.max_position < 1.0e-3f);
            CHECK(diff.max_velocity < 1.0e-3f);
        }
    }
}

namespace
{

// Multiplies a column-major matrix with a point, returning the homogeneous result.
void OracleMul(const f32* m, const f32* v, f32* out)
{
    for (u32 r = 0; r < 4; ++r)
    {
        out[r] = m[r] * v[0] + m[4 + r] * v[1] + m[8 + r] * v[2] + m[12 + r] * v[3];
    }
}

// The depth image of the plane y = 0 seen by `view` (sky, depth 1, above the horizon).
bool OracleFloorDepth(rhi::Device* device, const GpuDepthView& view, u32 w, u32 h, rhi::TextureHandle* out)
{
    Vector<f32> depth;
    depth.Resize(static_cast<usize>(w) * h);
    for (u32 py = 0; py < h; ++py)
    {
        for (u32 px = 0; px < w; ++px)
        {
            const f32 sx = (static_cast<f32>(px) + 0.5f) / static_cast<f32>(w) * 2.0f - 1.0f;
            const f32 sy = 1.0f - (static_cast<f32>(py) + 0.5f) / static_cast<f32>(h) * 2.0f;
            const f32 n_in[4] = {sx, sy, 0.0f, 1.0f};
            const f32 f_in[4] = {sx, sy, 1.0f, 1.0f};
            f32 n[4];
            f32 f[4];
            OracleMul(view.inverse_view_projection, n_in, n);
            OracleMul(view.inverse_view_projection, f_in, f);
            const f32 ny = n[1] / n[3];
            const f32 fy = f[1] / f[3];
            f32 value = 1.0f;
            const f32 t = -ny / (fy - ny);
            if (fy < ny && t > 0.0f && t < 1.0f)
            {
                const f32 p[4] = {n[0] / n[3] + t * (f[0] / f[3] - n[0] / n[3]), 0.0f,
                                  n[2] / n[3] + t * (f[2] / f[3] - n[2] / n[3]), 1.0f};
                f32 c[4];
                OracleMul(view.view_projection, p, c);
                value = c[2] / c[3];
            }
            depth[static_cast<usize>(py) * w + px] = value;
        }
    }
    rhi::TextureDesc td;
    td.width = w;
    td.height = h;
    td.format = rhi::Format::R32_Float;
    td.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    td.debug_name = "oracle depth";
    *out = device->CreateTexture(td);
    return out->IsValid() && device->UploadTexture(*out, 0, 0, depth.Data(), w * 4).ok;
}

}  // namespace

TEST_CASE("GPU step: collision with the depth image stops what falls behind the seen floor", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        constexpr u32 kSize = 64;
        renderer::Camera camera = renderer::MakeLookAtCamera(Vec3(0.0f, 8.0f, 8.0f), Vec3(0.0f, 0.0f, 0.0f),
                                                             Vec3(0.0f, 1.0f, 0.0f));
        camera.aspect = 1.0f;
        camera.near_plane = 0.5f;
        camera.far_plane = 60.0f;
        const ParticleView pv = MakeParticleView(camera);
        OracleDepth depth;
        REQUIRE(MakeGpuDepthView(pv.view_projection, pv.eye, pv.forward, kSize, kSize, &depth.view));
        REQUIRE(OracleFloorDepth(od.device.Get(), depth.view, kSize, kSize, &depth.texture));

        for (u32 variant = 0; variant < 3; ++variant)
        {
            // 0: over the seen floor, with depth; 1: the same without; 2: far outside the picture, with depth.
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = particles::ShapeKind::Box;
            d.shape.extent = Vec3(2.0f, 0.1f, 2.0f);
            d.speed = {0.0f, 0.0f};
            d.lifetime = {3.0f, 3.5f};
            d.spawn.rate = 100.0f;
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Gravity);
            d.collision.mode = particles::CollisionMode::Planes;
            d.collision.response = particles::CollisionResponse::Stick;
            d.collision.radius = 0.0f;
            REQUIRE(d.Validate() == Status::Ok);
            OracleDepth with = depth;
            if (variant == 2)
            {
                // The same floor seen by a camera far to the side: the particles are outside its picture.
                renderer::Camera other = renderer::MakeLookAtCamera(Vec3(100.0f, 8.0f, 8.0f), Vec3(100.0f, 0.0f, 0.0f),
                                                                    Vec3(0.0f, 1.0f, 0.0f));
                other.aspect = 1.0f;
                other.near_plane = 0.5f;
                other.far_plane = 60.0f;
                const ParticleView ov = MakeParticleView(other);
                REQUIRE(MakeGpuDepthView(ov.view_projection, ov.eye, ov.forward, kSize, kSize, &with.view));
                REQUIRE(OracleFloorDepth(od.device.Get(), with.view, kSize, kSize, &with.texture));
            }
            OracleRun run;
            REQUIRE(OracleRunScene(od.device.Get(), d, 90, &run, nullptr, nullptr, nullptr,
                                   variant == 1 ? nullptr : &with));
            u32 stuck = 0;
            u32 below = 0;
            f32 worst = 0.0f;
            for (u32 index = run.first_index; index != run.next_index; ++index)
            {
                const u32 slot = index % run.capacity;
                const u32 flags = OracleWord(run, GpuParticleArray::Flags, slot);
                if ((flags & particles::kParticleDead) != 0)
                {
                    continue;
                }
                const f32 y = OracleFloat(run, GpuParticleArray::PositionY, slot);
                if ((flags & particles::kParticleStuck) != 0)
                {
                    ++stuck;
                    worst = FMax(worst, Abs(y));
                }
                else if (y < -0.5f)
                {
                    ++below;
                }
            }
            if (variant == 2)
            {
                od.device->DestroyTexture(with.texture);
            }
            INFO("variant " << variant);
            if (variant == 0)
            {
                CHECK(stuck > 50);
                CHECK(below == 0);
                CHECK(worst < 0.05f);
            }
            else
            {
                CHECK(stuck == 0);
                CHECK(below > 50);
            }
        }
        od.device->DestroyTexture(depth.texture);
    }
}

TEST_CASE("GPU step: what the GPU takes and refuses", "[particles_render]")
{
    particles::EmitterDesc d = OracleBase();
    GpuSimParams p;
    d.shape.kind = particles::ShapeKind::Surface;
    CHECK(MakeGpuSimParams(d, nullptr, nullptr, &p) == Status::Unsupported);
    d.shape.kind = particles::ShapeKind::Point;
    d.collision.mode = particles::CollisionMode::World;
    CHECK(MakeGpuSimParams(d, nullptr, nullptr, &p) == Status::Unsupported);
    GpuTerrainCollider collider;
    collider.samples_x = collider.samples_z = 4;
    CHECK(MakeGpuSimParams(d, nullptr, &collider, &p) == Status::Ok);  // the height field makes World simulable
    CHECK(p.terrain == 1);
    CHECK(p.terrain_samples_x == 4);
    GpuTerrainCollider empty;  // what an empty TerrainCollision reports
    CHECK(MakeGpuSimParams(d, nullptr, &empty, &p) == Status::InvalidParam);
    d.collision.mode = particles::CollisionMode::Planes;
    particles::AnalyticCollision set;
    for (u32 i = 0; i < kGpuMaxSolids + 1; ++i)
    {
        REQUIRE(set.AddSphere(Vec3(static_cast<f32>(i), 0.0f, 0.0f), 0.2f) == Status::Ok);
        const Status s = MakeGpuSimParams(d, &set, nullptr, &p);
        CHECK(s == (i < kGpuMaxSolids ? Status::Ok : Status::Unsupported));
    }
    CHECK(MakeGpuSimParams(d, nullptr, nullptr, &p) == Status::Ok);
    CHECK(p.collide == 1);
    CHECK(p.sphere_count == 0);
}

TEST_CASE("GPU sort: the order is exactly the CPU's", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        particles::SortView view;
        view.eye = Vec3(0.0f, 4.0f, 10.0f);
        view.forward = Vec3(0.0f, -0.3f, -0.9539392f);
        for (u32 scene = 0; scene < 2; ++scene)
        {
            particles::EmitterDesc d = OracleBase();
            d.shape.kind = scene == 0 ? particles::ShapeKind::Cone : particles::ShapeKind::Box;
            d.shape.radius = 0.4f;
            d.spread = 0.5f;
            d.speed = {1.0f, 5.0f};
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Gravity);
            OracleRun run;
            d.lifetime = {0.3f, 1.5f};  // some are dead but still in the window
            REQUIRE(OracleRunScene(od.device.Get(), d, 90, &run, nullptr, &view));
            particles::SortScratch scratch;
            Vector<u32> order;
            REQUIRE(particles::SortParticles(run.cpu.buffer, particles::SortMode::Distance, view, &scratch, &order) ==
                    Status::Ok);
            REQUIRE(order.Size() > 100);
            REQUIRE(run.gpu_order.Size() >= order.Size());
            u32 mismatches = 0;
            for (usize i = 0; i < order.Size(); ++i)
            {
                if (run.gpu_order[i] != run.cpu.buffer.spawn_index[order[i]])
                {
                    ++mismatches;
                }
            }
            CHECK(mismatches == 0);
            // The dead come last: from the live count on, every entry is a dead particle.
            const OracleDiff diff = OracleCompare(run);
            CHECK(diff.gpu_alive == order.Size());
            CHECK(run.gpu_order.Size() > order.Size());
            for (usize i = order.Size(); i < run.gpu_order.Size(); ++i)
            {
                const u32 slot = run.gpu_order[i] % run.capacity;
                CHECK((OracleWord(run, GpuParticleArray::Flags, slot) & particles::kParticleDead) != 0);
            }
        }
    }
}

TEST_CASE("GPU sort: cost of the bitonic sort", "[.][particles_render][gpu][bench]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        for (u32 keys : {4096u, 16384u, 65536u, 262144u})
        {
            particles::EmitterDesc d = OracleBase();
            d.capacity = keys;
            d.lifetime = {100.0f, 100.0f};
            d.spawn.rate = 0.0f;
            d.spawn.burst_count = 1;
            d.spawn.bursts[0].time = 0.0f;
            d.spawn.bursts[0].count = keys;
            d.shape.kind = particles::ShapeKind::Sphere;
            d.shape.radius = 5.0f;
            GpuSimParams params;
            REQUIRE(MakeGpuSimParams(d, nullptr, nullptr, &params) == Status::Ok);
            GpuParticleSimulator sim;
            REQUIRE(sim.Init(nullptr, od.device.Get()) == Status::Ok);
            GpuParticleBufferConfig config;
            config.capacity = keys;
            config.seed = d.seed;
            config.lifetime_max = 100.0f;
            config.max_per_emitter = particles::kMaxEmitterParticles;
            GpuParticleBuffer buffer;
            REQUIRE(buffer.Init(nullptr, od.device.Get(), config) == Status::Ok);
            REQUIRE(buffer.SetSimulation(&sim, params) == Status::Ok);
            Vector<SpawnRecord> records;
            SpawnRecord record;
            buffer.PlanStep(keys, &record);
            records.Push(record);
            Vector<u32> words;
            REQUIRE(OracleDispatch(od.device.Get(), sim, buffer, records, OracleInputs(OracleStepParams()), &words));
            GpuParticleSort sorter;
            REQUIRE(sorter.Init(nullptr, od.device.Get(), &buffer) == Status::Ok);
            particles::SortView view;
            const u32 repeats = 20;
            u64 best = ~0ull;
            for (u32 r = 0; r < repeats + 1; ++r)
            {
                od.device->BeginFrame();
                rhi::CommandList* list = od.device->CreateCommandList();
                list->Begin();
                REQUIRE(sorter.Record(list, record, view, rhi::ResourceState::CopySrc));
                list->End();
                rhi::CommandList* lists[] = {list};
                const u64 start = os::MonotonicTimeNanos();
                REQUIRE(od.device->Submit(lists, 1) != 0);
                od.device->EndFrame();
                od.device->WaitIdle();
                const u64 nanos = os::MonotonicTimeNanos() - start;
                if (r > 0 && nanos < best)
                {
                    best = nanos;
                }
            }
            WARN(keys << " keys: " << static_cast<double>(best) / 1000.0 << " us per sort (best of " << repeats
                      << ", submit to idle)");
        }
    }
}

TEST_CASE("GPU step: particles per millisecond", "[.][particles_render][gpu][bench]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        for (u32 live : {100000u, 800000u})
        {
            particles::EmitterDesc d = OracleBase();
            d.capacity = live + live / 4;
            d.lifetime = {1.0f, 1.0f};
            d.shape.kind = particles::ShapeKind::Cone;
            d.spread = 0.2f;
            d.spawn.rate = static_cast<f32>(live);  // lifetime 1 s: `live` particles alive in steady state
            d.force_count = 1;
            d.forces[0] = OracleForce(particles::ForceKind::Noise);
            GpuSimParams params;
            REQUIRE(MakeGpuSimParams(d, nullptr, nullptr, &params) == Status::Ok);
            GpuParticleSimulator sim;
            REQUIRE(sim.Init(nullptr, od.device.Get()) == Status::Ok);
            GpuParticleBufferConfig config;
            config.capacity = d.capacity;
            config.seed = d.seed;
            config.lifetime_max = 1.0f;
            config.max_per_emitter = particles::kMaxEmitterParticles;
            GpuParticleBuffer buffer;
            REQUIRE(buffer.Init(nullptr, od.device.Get(), config) == Status::Ok);
            REQUIRE(buffer.SetSimulation(&sim, params) == Status::Ok);
            Vector<SpawnRecord> records;
            const u32 steps = 120;
            for (u32 k = 0; k < steps; ++k)
            {
                SpawnRecord record;
                buffer.PlanStep(live / 60, &record);
                records.Push(record);
            }
            Vector<u32> words;
            const GpuStepInputs inputs = OracleInputs(OracleStepParams());
            REQUIRE(OracleDispatch(od.device.Get(), sim, buffer, records, inputs, &words));  // warm up
            const u64 start = os::MonotonicTimeNanos();
            REQUIRE(OracleDispatch(od.device.Get(), sim, buffer, records, inputs, &words));
            const u64 nanos = os::MonotonicTimeNanos() - start;
            // The first second fills the ring; count the work as the window of each step.
            u64 work = 0;
            for (usize k = 0; k < records.Size(); ++k)
            {
                work += records[k].window_count;
            }
            INFO("live " << live << ": " << work << " particle-steps in " << nanos / 1000
                         << " us (with the upload and the readback of the ring)");
            WARN("live " << live << ": " << static_cast<double>(work) / (static_cast<double>(nanos) / 1.0e6)
                         << " particle-steps per millisecond");
        }
    }
}

TEST_CASE("GPU step: cost of the collision modes", "[.][particles_render][gpu][bench]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        renderer::DeviceResources registry;
        constexpr u32 kSamples = 129;
        const renderer::GpuTexturePtr hills = OracleHills(od.device.Get(), &registry, kSamples);
        REQUIRE(hills);
        TerrainCollision terrain;
        REQUIRE(terrain.Make(hills, kSamples, kSamples, 0.5f, 0.0f, 6.0f, Vec3(-32.0f, 0.0f, -32.0f)) == Status::Ok);
        renderer::Camera camera = renderer::MakeLookAtCamera(Vec3(0.0f, 8.0f, 8.0f), Vec3(0.0f, 0.0f, 0.0f),
                                                             Vec3(0.0f, 1.0f, 0.0f));
        camera.aspect = 1.0f;
        camera.near_plane = 0.5f;
        camera.far_plane = 60.0f;
        const ParticleView pv = MakeParticleView(camera);
        OracleDepth depth;
        REQUIRE(MakeGpuDepthView(pv.view_projection, pv.eye, pv.forward, 1920, 1080, &depth.view));
        REQUIRE(OracleFloorDepth(od.device.Get(), depth.view, 1920, 1080, &depth.texture));
        const char* names[] = {"no collision", "analytic plane", "height field", "depth image"};
        for (u32 live : {100000u, 800000u})
        {
            for (u32 mode = 0; mode < 4; ++mode)
            {
                particles::EmitterDesc d = OracleBase();
                d.capacity = live + live / 4;
                d.lifetime = {1.0f, 1.0f};
                d.shape.kind = particles::ShapeKind::Box;
                d.shape.extent = Vec3(8.0f, 0.5f, 8.0f);
                d.speed = {0.0f, 2.0f};
                d.spawn.rate = static_cast<f32>(live);
                d.force_count = 1;
                d.forces[0] = OracleForce(particles::ForceKind::Gravity);
                d.collision.mode = mode == 0 ? particles::CollisionMode::Off
                                             : (mode == 2 ? particles::CollisionMode::World
                                                          : particles::CollisionMode::Planes);
                d.collision.response = particles::CollisionResponse::Bounce;
                particles::AnalyticCollision set;
                REQUIRE(set.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f) == Status::Ok);
                GpuSimParams params;
                REQUIRE(MakeGpuSimParams(d, mode == 1 ? &set : nullptr, mode == 2 ? &terrain.Collider() : nullptr,
                                         &params) == Status::Ok);
                GpuStepInputs inputs = OracleInputs(OracleStepParams());
                if (mode == 3)
                {
                    params.depth = 1;
                    inputs.depth = depth.texture;
                    inputs.depth_view = depth.view;
                }
                GpuParticleSimulator sim;
                REQUIRE(sim.Init(nullptr, od.device.Get()) == Status::Ok);
                GpuParticleBufferConfig config;
                config.capacity = d.capacity;
                config.seed = d.seed;
                config.lifetime_max = 1.0f;
                config.max_per_emitter = particles::kMaxEmitterParticles;
                GpuParticleBuffer buffer;
                REQUIRE(buffer.Init(nullptr, od.device.Get(), config) == Status::Ok);
                REQUIRE(buffer.SetSimulation(&sim, params, mode == 2 ? terrain.Texture() : renderer::GpuTexturePtr()) ==
                        Status::Ok);
                Vector<SpawnRecord> records;
                for (u32 k = 0; k < 120; ++k)
                {
                    SpawnRecord record;
                    buffer.PlanStep(live / 60, &record);
                    records.Push(record);
                }
                Vector<u32> words;
                REQUIRE(OracleDispatch(od.device.Get(), sim, buffer, records, inputs, &words));  // warm up
                const u64 start = os::MonotonicTimeNanos();
                REQUIRE(OracleDispatch(od.device.Get(), sim, buffer, records, inputs, &words));
                const u64 nanos = os::MonotonicTimeNanos() - start;
                u64 work = 0;
                for (usize k = 0; k < records.Size(); ++k)
                {
                    work += records[k].window_count;
                }
                WARN("live " << live << ", " << names[mode] << ": "
                             << static_cast<double>(work) / (static_cast<double>(nanos) / 1.0e6)
                             << " particle-steps per millisecond");
            }
        }
        od.device->DestroyTexture(depth.texture);
    }
}

TEST_CASE("TerrainCollision: heights, hits and what it refuses", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        renderer::DeviceResources registry;
        constexpr u32 kSamples = 9;
        // A ramp along x: sample value = x / 8, so with range 0..8 and a cell of 1 the height is x.
        renderer::TextureImage image;
        image.desc.width = kSamples;
        image.desc.height = kSamples;
        image.desc.format = rhi::Format::R16_UNorm;
        image.desc.usage = rhi::TextureUsage::Sampled;
        image.pixels.Resize(static_cast<usize>(kSamples) * kSamples * 2);
        for (u32 z = 0; z < kSamples; ++z)
        {
            for (u32 x = 0; x < kSamples; ++x)
            {
                const u32 v = x * 65535 / 8;
                image.pixels[(static_cast<usize>(z) * kSamples + x) * 2] = static_cast<byte>(v & 0xFF);
                image.pixels[(static_cast<usize>(z) * kSamples + x) * 2 + 1] = static_cast<byte>(v >> 8);
            }
        }
        renderer::GpuTexturePtr ramp = MakeShared<renderer::GpuTexture>();
        REQUIRE(ramp->Create(od.device.Get(), Move(image), &registry, "ramp"));
        TerrainCollision terrain;
        CHECK(terrain.Make(ramp, kSamples, kSamples, 1.0f, 0.0f, 8.0f, Vec3(0.0f, 0.0f, 0.0f)) == Status::Ok);
        CHECK(terrain.Make(ramp, 5, kSamples, 1.0f, 0.0f, 8.0f, Vec3(0.0f, 0.0f, 0.0f)) == Status::InvalidParam);
        CHECK(terrain.Make(ramp, kSamples, kSamples, 0.0f, 0.0f, 8.0f, Vec3(0.0f, 0.0f, 0.0f)) == Status::InvalidParam);
        CHECK(terrain.Make(ramp, kSamples, kSamples, 1.0f, 8.0f, 8.0f, Vec3(0.0f, 0.0f, 0.0f)) == Status::InvalidParam);
        CHECK(terrain.Texture() == nullptr);  // a refused call leaves the object empty
        REQUIRE(terrain.Make(ramp, kSamples, kSamples, 1.0f, 0.0f, 8.0f, Vec3(0.0f, 1.0f, 0.0f)) == Status::Ok);

        bool inside = false;
        CHECK(Abs(terrain.HeightAt(3.5f, 2.0f, &inside) - 4.5f) < 1.0e-3f);  // 3.5 on the ramp, raised by the origin
        CHECK(inside);
        terrain.HeightAt(-0.1f, 2.0f, &inside);
        CHECK_FALSE(inside);
        terrain.HeightAt(8.1f, 2.0f, &inside);
        CHECK_FALSE(inside);

        particles::CollisionHit hit;
        particles::CollisionSegment seg;
        seg.from = Vec3(4.0f, 10.0f, 4.0f);
        seg.to = Vec3(4.0f, 0.0f, 4.0f);  // straight down onto the ramp at height 5
        terrain.Raycast(seg, &hit);
        CHECK(hit.hit);
        CHECK_FALSE(hit.inside);
        CHECK(Abs(hit.fraction - 0.5f) < 1.0e-3f);
        CHECK(Abs(hit.point.y - 5.0f) < 1.0e-3f);
        // The slope rises toward +x by one per metre: the normal leans toward -x, at 45 degrees.
        CHECK(Abs(hit.normal.x + 0.70710678f) < 1.0e-3f);
        CHECK(Abs(hit.normal.y - 0.70710678f) < 1.0e-3f);
        CHECK(Abs(hit.normal.z) < 1.0e-4f);

        seg.from = Vec3(4.0f, 2.0f, 4.0f);  // starts under the surface: inside
        terrain.Raycast(seg, &hit);
        CHECK(hit.hit);
        CHECK(hit.inside);
        CHECK(hit.fraction == 0.0f);

        seg.from = Vec3(4.0f, 10.0f, 4.0f);
        seg.to = Vec3(4.0f, 8.0f, 4.0f);  // stays above
        terrain.Raycast(seg, &hit);
        CHECK_FALSE(hit.hit);

        seg.to = Vec3(20.0f, 0.0f, 4.0f);  // ends off the map: nothing
        terrain.Raycast(seg, &hit);
        CHECK_FALSE(hit.hit);

        // A buffer refuses a height field without its texture or with another size, and keeps what it had.
        particles::EmitterDesc d = OracleBase();
        d.collision.mode = particles::CollisionMode::World;
        GpuSimParams params;
        REQUIRE(MakeGpuSimParams(d, nullptr, &terrain.Collider(), &params) == Status::Ok);
        GpuParticleSimulator sim;
        REQUIRE(sim.Init(nullptr, od.device.Get()) == Status::Ok);
        GpuParticleBufferConfig config;
        config.capacity = d.capacity;
        config.seed = d.seed;
        config.lifetime_max = d.lifetime.max;
        config.max_per_emitter = particles::kMaxEmitterParticles;
        GpuParticleBuffer buffer;
        REQUIRE(buffer.Init(nullptr, od.device.Get(), config) == Status::Ok);
        CHECK(buffer.SetSimulation(&sim, params) == Status::InvalidParam);
        params.terrain_samples_x = 5;
        CHECK(buffer.SetSimulation(&sim, params, terrain.Texture()) == Status::InvalidParam);
        params.terrain_samples_x = kSamples;
        CHECK(buffer.SetSimulation(&sim, params, terrain.Texture()) == Status::Ok);
    }
}

TEST_CASE("GPU sort: a sorter whose buffer was initialised again refuses to record", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        rhi::Device* device = od.device.Get();
        GpuParticleBufferConfig config;
        config.capacity = 16;
        GpuParticleBuffer buffer;
        REQUIRE(buffer.Init(nullptr, device, config) == Status::Ok);
        GpuParticleSort sorter;
        REQUIRE(sorter.Init(nullptr, device, &buffer) == Status::Ok);
        CHECK(sorter.Usable());
        config.capacity = 4096;
        REQUIRE(buffer.Init(nullptr, device, config) == Status::Ok);
        CHECK(sorter.Live());
        CHECK_FALSE(sorter.Usable());
        SpawnRecord record;
        record.capacity = 4096;
        record.window_count = 4096;
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        CHECK_FALSE(sorter.Record(list, record, particles::SortView{Vec3(0, 0, 0), Vec3(0, 0, -1)},
                                  rhi::ResourceState::CopyDst));
        list->End();
        device->EndFrame();
        device->WaitIdle();
        REQUIRE(sorter.Init(nullptr, device, &buffer) == Status::Ok);
        CHECK(sorter.Usable());
    }
}

TEST_CASE("GPU world: sub-emitters spawn where the CPU's do, as many of them", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        rhi::Device* device = od.device.Get();
        particles::EmitterDesc drops;
        drops.capacity = 1000;
        drops.spawn.rate = 200.0f;
        drops.lifetime = {5.0f, 5.0f};
        drops.speed = {0.0f, 0.0f};
        drops.collision.mode = particles::CollisionMode::Planes;
        drops.collision.response = particles::CollisionResponse::Kill;
        particles::EmitterDesc splash;
        splash.capacity = 4000;
        splash.spawn.rate = 0.0f;
        splash.lifetime = {10.0f, 10.0f};
        splash.speed = {0.0f, 0.0f};
        particles::AnalyticCollision ground;
        ground.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f);
        constexpr u64 kFrame = 16666667;

        GpuWorldBackend backend;
        REQUIRE(backend.Init(nullptr, device) == Status::Ok);
        particles::ParticleConfig cfg;
        particles::ParticleWorld reference(cfg, nullptr);
        particles::ParticleWorld world(cfg, nullptr);
        world.SetGpuBackend(&backend);
        particles::ParticleWorld* worlds[2] = {&reference, &world};
        particles::ParticleHandle h[2][3];
        for (u32 w = 0; w < 2; ++w)
        {
            worlds[w]->SetCollision(&ground, nullptr);
            worlds[w]->SetGravity(Vec3(0.0f, -9.8f, 0.0f));
            particles::EmitterOptions options;
            options.position = Vec3(0.0f, 1.0f, 0.0f);
            REQUIRE(worlds[w]->Create(drops, options, &h[w][0]) == Status::Ok);
            REQUIRE(worlds[w]->Create(splash, particles::EmitterOptions(), &h[w][1]) == Status::Ok);
            REQUIRE(worlds[w]->Create(splash, particles::EmitterOptions(), &h[w][2]) == Status::Ok);
            particles::SubEmitterLink hit;
            hit.kind = particles::ParticleEventKind::Collision;
            hit.count = 3;
            REQUIRE(worlds[w]->Link(h[w][0], hit, h[w][1]) == Status::Ok);
            particles::SubEmitterLink death;
            death.count = 2;
            REQUIRE(worlds[w]->Link(h[w][0], death, h[w][2]) == Status::Ok);
        }
        for (u32 i = 0; i < 3; ++i)
        {
            REQUIRE(world.Simulator(h[1][i]) == particles::SimulatorKind::Gpu);
        }
        for (u32 frame = 0; frame < 120; ++frame)
        {
            reference.Update(kFrame);
            world.Update(kFrame);
            device->BeginFrame();
            rhi::CommandList* list = device->CreateCommandList();
            list->Begin();
            backend.Record(list);
            list->End();
            rhi::CommandList* lists[] = {list};
            REQUIRE(device->Submit(lists, 1) != 0);
            device->EndFrame();
        }
        device->WaitIdle();
        const u64 landed = reference.State(h[0][0])->stats.collisions;
        REQUIRE(landed > 200);
        for (u32 child = 1; child < 3; ++child)
        {
            const u32 per = child == 1 ? 3 : 2;
            const GpuParticleBuffer* buffer = backend.Buffer(child);
            REQUIRE(buffer != nullptr);
            REQUIRE(buffer->Args().IsValid());
            u32 args[4] = {};
            REQUIRE(device->ReadbackBuffer(buffer->Args(), 0, args, sizeof(args)));
            CHECK(reference.State(h[0][child])->stats.spawned == per * landed);
            // What the parent's lists asked for, within one percent of the CPU.
            CHECK(Abs(static_cast<f32>(args[3]) - static_cast<f32>(per * landed)) <=
                  0.01f * static_cast<f32>(per * landed));
            Vector<u32> words;
            words.Resize(static_cast<usize>(buffer->Layout().total_bytes / 4));
            REQUIRE(device->ReadbackBuffer(buffer->Storage(), 0, words.Data(), words.Size() * 4));
            const u32 stride = static_cast<u32>(buffer->Layout().array_bytes / 4);
            u32 alive = 0;
            for (u32 s = 0; s < splash.capacity; ++s)
            {
                if ((words[static_cast<u32>(GpuParticleArray::Flags) * stride + s] & particles::kParticleDead) != 0)
                {
                    continue;
                }
                ++alive;
                f32 y = 0.0f;
                MemCopy(&y, &words[static_cast<u32>(GpuParticleArray::PositionY) * stride + s], sizeof(y));
            }
            CHECK(alive == args[3]);
        }
    }
}

TEST_CASE("GPU world: a child's list is read once, its ring is its limit, and it outlives its parent",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        rhi::Device* device = od.device.Get();
        GpuWorldBackend backend;
        REQUIRE(backend.Init(nullptr, device) == Status::Ok);
        particles::ParticleWorld world(particles::ParticleConfig(), nullptr);
        world.SetGpuBackend(&backend);
        // Ten particles, late, once: they die of age on the last step the ring holds them.
        particles::EmitterDesc once;
        once.capacity = 100;
        once.spawn.rate = 0.0f;
        once.spawn.looping = false;
        once.spawn.start_delay = 0.2f;
        once.spawn.burst_count = 1;
        once.spawn.bursts[0] = {0.0f, 10, 0.0f, 0};
        once.lifetime = {0.2f, 0.2f};
        particles::EmitterDesc spark;
        spark.capacity = 32;  // less than one event list asks for
        spark.spawn.rate = 0.0f;
        spark.lifetime = {30.0f, 30.0f};
        particles::ParticleHandle p;
        particles::ParticleHandle c;
        REQUIRE(world.Create(once, particles::EmitterOptions(), &p) == Status::Ok);
        REQUIRE(world.Create(spark, particles::EmitterOptions(), &c) == Status::Ok);
        particles::SubEmitterLink link;
        link.count = 64;
        REQUIRE(world.Link(p, link, c) == Status::Ok);
        REQUIRE(world.Simulator(c) == particles::SimulatorKind::Gpu);
        const auto frames = [&](u32 count)
        {
            for (u32 i = 0; i < count; ++i)
            {
                world.Update(16666667);
                device->BeginFrame();
                rhi::CommandList* list = device->CreateCommandList();
                list->Begin();
                backend.Record(list);
                list->End();
                rhi::CommandList* lists[] = {list};
                REQUIRE(device->Submit(lists, 1) != 0);
                device->EndFrame();
            }
            device->WaitIdle();
        };
        const auto alive = [&]()
        {
            const GpuParticleBuffer* buffer = backend.Buffer(1);
            Vector<u32> words;
            words.Resize(static_cast<usize>(buffer->Layout().total_bytes / 4));
            REQUIRE(device->ReadbackBuffer(buffer->Storage(), 0, words.Data(), words.Size() * 4));
            const u32 stride = static_cast<u32>(buffer->Layout().array_bytes / 4);
            u32 n = 0;
            for (u32 s = 0; s < spark.capacity; ++s)
            {
                n += (words[static_cast<u32>(GpuParticleArray::Flags) * stride + s] & particles::kParticleDead) == 0
                         ? 1
                         : 0;
            }
            return n;
        };
        const auto asked = [&]()
        {
            u32 args[4] = {};
            REQUIRE(device->ReadbackBuffer(backend.Buffer(1)->Args(), 0, args, sizeof(args)));
            return args[3];
        };
        frames(60);
        CHECK(asked() == 32);
        CHECK(alive() == 32);
        // A changed parameter keeps the count of what was asked.
        particles::EmitterDesc changed = spark;
        changed.speed = {2.0f, 2.0f};
        REQUIRE(world.SetParameter(c, changed) == Status::Ok);
        frames(2);
        CHECK(asked() == 32);
        CHECK(alive() == 32);
        REQUIRE(world.Destroy(p) == Status::Ok);
        frames(30);
        CHECK(alive() == 32);
        CHECK(world.Count(c) == spark.capacity);
    }
}

TEST_CASE("GPU world: a spawn that loses its probability roll leaves the particle in its slot alone",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        OracleDevice od(api);
        rhi::Device* device = od.device.Get();
        GpuWorldBackend backend;
        REQUIRE(backend.Init(nullptr, device) == Status::Ok);
        particles::ParticleWorld world(particles::ParticleConfig(), nullptr);
        world.SetGpuBackend(&backend);
        particles::EmitterDesc source;
        source.capacity = 100;
        source.spawn.rate = 60.0f;
        source.lifetime = {0.1f, 0.1f};
        particles::EmitterDesc spark;
        spark.capacity = 32;
        spark.spawn.rate = 0.0f;
        spark.lifetime = {30.0f, 30.0f};
        particles::ParticleHandle p;
        particles::ParticleHandle c;
        REQUIRE(world.Create(source, particles::EmitterOptions(), &p) == Status::Ok);
        REQUIRE(world.Create(spark, particles::EmitterOptions(), &c) == Status::Ok);
        particles::SubEmitterLink link;
        link.count = 4;
        link.probability = 0.5f;
        REQUIRE(world.Link(p, link, c) == Status::Ok);
        REQUIRE(world.Simulator(c) == particles::SimulatorKind::Gpu);
        for (u32 i = 0; i < 120; ++i)
        {
            world.Update(16666667);
            device->BeginFrame();
            rhi::CommandList* list = device->CreateCommandList();
            list->Begin();
            backend.Record(list);
            list->End();
            rhi::CommandList* lists[] = {list};
            REQUIRE(device->Submit(lists, 1) != 0);
            device->EndFrame();
        }
        device->WaitIdle();
        const GpuParticleBuffer* buffer = backend.Buffer(1);
        u32 args[4] = {};
        REQUIRE(device->ReadbackBuffer(buffer->Args(), 0, args, sizeof(args)));
        CHECK(args[3] > 10 * spark.capacity);  // the ring was gone round many times
        Vector<u32> words;
        words.Resize(static_cast<usize>(buffer->Layout().total_bytes / 4));
        REQUIRE(device->ReadbackBuffer(buffer->Storage(), 0, words.Data(), words.Size() * 4));
        const u32 stride = static_cast<u32>(buffer->Layout().array_bytes / 4);
        u32 alive = 0;
        for (u32 slot = 0; slot < spark.capacity; ++slot)
        {
            alive += (words[static_cast<u32>(GpuParticleArray::Flags) * stride + slot] & particles::kParticleDead) == 0;
        }
        // Every slot has had a spawn that won its roll, and nothing has died of age.
        CHECK(alive == spark.capacity);
    }
}
