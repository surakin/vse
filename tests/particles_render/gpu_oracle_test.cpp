// The GPU particle step against the CPU reference: the same scenes run on both, and the particles are compared by spawn
// index. The scenes with only `+ - *` in them must agree to the bit; those with a square root or a division within a
// small tolerance. Needs a Vulkan device (it skips without one).
#include "build_defs.h"

#if ENGINE_RHI_HAVE_VULKAN

#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "gpu_fixture.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "particles/particle_cpu.h"
#include "particles/particle_types.h"
#include "os/os.h"
#include "particles/particle_sort.h"
#include "particles_render/gpu_particle_simulator.h"
#include "particles_render/gpu_particle_sort.h"
#include "renderer/device_resources.h"
#include "rhi/device_host.h"
#include "rhi/rhi.h"
#include "rhi/vulkan/vulkan_device.h"

using namespace vse;
using namespace vse::particles_render;
using particles::Status;

namespace
{

struct OracleDevice
{
    gpu_test::GpuFixture fx;
    rhi::vulkan::VulkanDevicePtr device;
    OracleDevice()
    {
        fx.RequireValidation();
        rhi::DeviceCreateInfo info;
        info.validation = rhi::ValidationSetting::On;
        info.sync_validation = true;
        info.pipeline_cache = false;
        device = rhi::vulkan::VulkanDevice::Create(info);
        if (device == nullptr)
        {
            SKIP("no suitable Vulkan device");
        }
    }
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

// Runs the scene on the CPU, feeding the spawn counts of each CPU step to the GPU plan, and reads the ring back.
bool OracleRunScene(rhi::Device* device, const particles::EmitterDesc& desc, u32 steps, OracleRun* out,
                    const particles::AnalyticCollision* analytic = nullptr,
                    const particles::SortView* sort_view = nullptr)
{
    particles::StepParams sp = OracleStepParams();
    sp.planes = analytic;
    if (particles::CpuEmitterState::Create(desc, &out->cpu) != Status::Ok)
    {
        return false;
    }
    GpuSimParams params;
    if (MakeGpuSimParams(desc, analytic, &params) != Status::Ok)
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
    GpuParticleBuffer buffer;
    if (buffer.Init(nullptr, device, config) != Status::Ok || buffer.SetSimulation(&sim, params) != Status::Ok)
    {
        return false;
    }
    out->layout = buffer.Layout();
    out->capacity = desc.capacity;
    const GpuStepInputs inputs = OracleInputs(sp);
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
    if (!sorter.Record(list, records[records.Size() - 1], *sort_view, rhi::ResourceState::CopySrc,
                       rhi::ResourceState::Undefined))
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
    OracleDevice od;
    // Edge shape, no spread, forces of `+ - *` only: gravity, a wind (table sine) and linear drag (no division: a curve
    // divides).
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

TEST_CASE("GPU step: the scenes with roots and divisions agree within the tolerance", "[particles_render][gpu]")
{
    OracleDevice od;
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

TEST_CASE("GPU step: one scene twice on one device gives the same bytes", "[particles_render][gpu]")
{
    OracleDevice od;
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

TEST_CASE("GPU step: a device reset rebuilds the objects and a replay reproduces the particles",
          "[particles_render][gpu]")
{
    gpu_test::GpuFixture fx;
    fx.RequireValidation();
    renderer::DeviceResources registry;
    rhi::DeviceHost host;
    host.AddObserver(&registry, 0);
    rhi::DeviceCreateInfo info;
    info.backend = rhi::Backend::Vulkan;
    info.validation = rhi::ValidationSetting::On;
    info.pipeline_cache = false;
    if (!host.Create(info, rhi::SwapchainDesc{}))
    {
        SKIP("no suitable Vulkan device");
    }
    particles::EmitterDesc d = OracleBase();
    d.shape.kind = particles::ShapeKind::Sphere;
    d.force_count = 1;
    d.forces[0] = OracleForce(particles::ForceKind::Gravity);
    const particles::StepParams sp = OracleStepParams();
    particles::CpuEmitterState cpu;
    REQUIRE(particles::CpuEmitterState::Create(d, &cpu) == Status::Ok);
    GpuSimParams params;
    REQUIRE(MakeGpuSimParams(d, nullptr, &params) == Status::Ok);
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
        REQUIRE(host.Recreate(info, rhi::SwapchainDesc{}));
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

TEST_CASE("GPU step: collision with the analytic set follows the CPU", "[particles_render][gpu]")
{
    OracleDevice od;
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

TEST_CASE("GPU step: what the GPU takes and refuses", "[particles_render]")
{
    particles::EmitterDesc d = OracleBase();
    GpuSimParams p;
    d.shape.kind = particles::ShapeKind::Surface;
    CHECK(MakeGpuSimParams(d, nullptr, &p) == Status::Unsupported);
    d.shape.kind = particles::ShapeKind::Point;
    d.collision.mode = particles::CollisionMode::World;
    CHECK(MakeGpuSimParams(d, nullptr, &p) == Status::Unsupported);
    d.collision.mode = particles::CollisionMode::Planes;
    particles::AnalyticCollision set;
    for (u32 i = 0; i < kGpuMaxSolids + 1; ++i)
    {
        REQUIRE(set.AddSphere(Vec3(static_cast<f32>(i), 0.0f, 0.0f), 0.2f) == Status::Ok);
        const Status s = MakeGpuSimParams(d, &set, &p);
        CHECK(s == (i < kGpuMaxSolids ? Status::Ok : Status::Unsupported));
    }
    CHECK(MakeGpuSimParams(d, nullptr, &p) == Status::Ok);
    CHECK(p.collide == 1);
    CHECK(p.sphere_count == 0);
}

TEST_CASE("GPU sort: the order is exactly the CPU's", "[particles_render][gpu]")
{
    OracleDevice od;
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

TEST_CASE("GPU sort: cost of the bitonic sort", "[.][particles_render][gpu][bench]")
{
    OracleDevice od;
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
        REQUIRE(MakeGpuSimParams(d, nullptr, &params) == Status::Ok);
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
            REQUIRE(sorter.Record(list, record, view, rhi::ResourceState::CopySrc, rhi::ResourceState::Undefined));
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

TEST_CASE("GPU step: particles per millisecond", "[.][particles_render][gpu][bench]")
{
    OracleDevice od;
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
        REQUIRE(MakeGpuSimParams(d, nullptr, &params) == Status::Ok);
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

#endif  // ENGINE_RHI_HAVE_VULKAN
