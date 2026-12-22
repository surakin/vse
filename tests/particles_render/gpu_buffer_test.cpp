// The GPU particle storage: its layout, the spawn plan, the spawn record upload and the reset rule, on the null device.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "particles/particle_types.h"
#include "particles/particle_world.h"
#include "particles_render/gpu_world_backend.h"
#include "particles_render/gpu_particle_buffer.h"
#include "particles_render/particle_draws.h"
#include "renderer/device_resources.h"
#include "rhi/backends/backends.h"
#include "rhi/device_host.h"
#include "rhi/null/null_device.h"
#include "rhi/rhi_log.h"

using namespace vse;
using namespace vse::particles_render;
using particles::Status;

namespace
{

rhi::DeviceCreateInfo GpuBufferNullCreate()
{
    rhi::DeviceCreateInfo info;
    info.backend = rhi::Backend::Null;
    return info;
}

struct GpuBufferRig
{
    renderer::DeviceResources registry;
    rhi::DeviceHost host;
    GpuBufferRig() { host.AddObserver(&registry, 0); }
    ~GpuBufferRig() { host.Destroy(); }
    bool Create() { return host.Create(GpuBufferNullCreate(), rhi::SwapchainDesc{}); }
    bool Reset() { return host.Recreate(GpuBufferNullCreate(), rhi::SwapchainDesc{}); }
};

GpuParticleBufferConfig GpuBufferConfig(u32 capacity)
{
    GpuParticleBufferConfig c;
    c.capacity = capacity;
    c.seed = 7;
    c.steps_per_second = 60;
    c.lifetime_max = 1.0f;  // 61 steps
    return c;
}

}  // namespace

TEST_CASE("GpuParticleLayout: arrays are aligned, in order and do not overlap", "[particles_render]")
{
    GpuParticleLayout l;
    REQUIRE(GpuParticleLayout::Make(1000, 256, &l) == Status::Ok);
    CHECK(l.capacity == 1000);
    CHECK(l.array_bytes == 4096);  // 4000 rounded up to 256
    CHECK(l.total_bytes == 4096u * kGpuParticleArrays);
    for (u32 i = 0; i < kGpuParticleArrays; ++i)
    {
        CHECK(l.offset[i] % 256 == 0);
        if (i > 0)
        {
            CHECK(l.offset[i] - l.offset[i - 1] >= 4000);
        }
    }
    REQUIRE(GpuParticleLayout::Make(64, 0, &l) == Status::Ok);  // 0 counts as 1
    CHECK(l.array_bytes == 256);
    REQUIRE(GpuParticleLayout::Make(particles::kMaxEmitterParticles, 256, &l) == Status::Ok);
    CHECK(l.total_bytes == static_cast<u64>(particles::kMaxEmitterParticles) * 4 * kGpuParticleArrays);
    CHECK(GpuParticleLayout::Make(0, 256, &l) == Status::InvalidParam);
    CHECK(l.total_bytes == 0);
    CHECK(GpuParticleLayout::Make(particles::kMaxEmitterParticles + 1, 256, &l) == Status::InvalidParam);
    CHECK(GpuParticleLayout::Make(10, 100, &l) == Status::InvalidParam);  // not a power of two
}

TEST_CASE("GpuParticleBuffer: creation checks its numbers and its budget", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    rhi::Device* device = rig.host.GetDevice();
    const rhi::ResourceCounts before = device->Resources();
    GpuParticleBuffer b;
    GpuParticleBufferConfig c = GpuBufferConfig(0);
    CHECK(b.Init(&rig.registry, device, c) == Status::InvalidParam);
    c = GpuBufferConfig(100);
    c.steps_per_second = 5;
    CHECK(b.Init(&rig.registry, device, c) == Status::InvalidParam);
    c = GpuBufferConfig(100);
    c.lifetime_max = Limits<f32>::QuietNaN();
    CHECK(b.Init(&rig.registry, device, c) == Status::InvalidParam);
    c = GpuBufferConfig(100);
    c.lifetime_max = 0.0f;
    CHECK(b.Init(&rig.registry, device, c) == Status::InvalidParam);
    c = GpuBufferConfig(200000);
    c.max_per_emitter = 100000;
    CHECK(b.Init(&rig.registry, device, c) == Status::Budget);
    CHECK(rig.registry.Count() == 0);
    CHECK(device->Resources().buffers == before.buffers);  // nothing stayed allocated
    CHECK_FALSE(b.Live());

    REQUIRE(b.Init(&rig.registry, device, GpuBufferConfig(1000)) == Status::Ok);
    CHECK(b.Live());
    CHECK(b.Storage().IsValid());
    CHECK(rig.registry.Count() == 1);
    CHECK(device->Resources().buffers == before.buffers + 1);
    CHECK(b.Layout().total_bytes >= 1000u * 4 * kGpuParticleArrays);
}

TEST_CASE("GpuParticleBuffer: a device that refuses the allocation is reported by value", "[particles_render]")
{
    rhi::NullDeviceOptions options;
    options.max_buffer_bytes = 1 << 16;
    rhi::NullDevicePtr device = rhi::CreateNullDevice(options);
    device->BeginFrame();
    GpuParticleBuffer b;
    const bool saved = rhi::LogRhi.Enabled();
    rhi::LogRhi.SetEnabled(false);
    CHECK(b.Init(nullptr, device.Get(), GpuBufferConfig(100000)) == Status::Budget);
    rhi::LogRhi.SetEnabled(saved);
    CHECK_FALSE(b.Live());
    CHECK(device->Resources().buffers == 0);
    device->EndFrame();
}

TEST_CASE("GpuParticleBuffer: the plan numbers the spawns and slides the window", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    GpuParticleBuffer b;
    REQUIRE(b.Init(&rig.registry, rig.host.GetDevice(), GpuBufferConfig(100)) == Status::Ok);
    SpawnRecord r;
    CHECK(b.PlanStep(10, &r) == 10);
    CHECK(r.first_index == 0);
    CHECK(r.count == 10);
    CHECK(r.capacity == 100);
    CHECK(r.seed == 7);
    CHECK(r.start_time == 0.0f);
    CHECK(r.window_first_index == 0);
    CHECK(r.window_count == 10);
    CHECK(b.PlanStep(0, &r) == 0);  // an empty step still advances time
    CHECK(r.count == 0);
    CHECK(r.first_index == 10);
    CHECK(r.step == 1);
    CHECK(r.start_time > 0.0f);
    CHECK(b.PlanStep(20, &r) == 20);
    CHECK(r.first_index == 10);
    CHECK(r.window_count == 30);
    // The ring is full at 100: 70 more fit, the rest are dropped and counted.
    CHECK(b.PlanStep(100, &r) == 70);
    CHECK(b.Dropped() == 30);
    CHECK(r.window_count == 100);
    CHECK(b.PlanStep(5, &r) == 0);
    CHECK(b.Dropped() == 35);
    // After the longest lifetime (61 steps) the first group has left; room opens up.
    for (u32 i = 0; i < 70; ++i)
    {
        b.PlanStep(0, &r);
    }
    CHECK(r.window_count == 0);
    CHECK(r.window_first_index == b.NextIndex());
    CHECK(b.PlanStep(100, &r) == 100);
    CHECK(r.first_index == 100);  // indices keep counting; the slot is the index modulo the capacity
}

TEST_CASE("GpuParticleBuffer: the record is written to the frame's ring", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    rhi::Device* device = rig.host.GetDevice();
    GpuParticleBuffer b;
    REQUIRE(b.Init(&rig.registry, device, GpuBufferConfig(100)) == Status::Ok);
    rhi::UniformRing ring(device, 4096);
    REQUIRE(ring.Valid());
    device->BeginFrame();
    ring.BeginFrame();
    SpawnRecord r;
    b.PlanStep(12, &r);
    rhi::UniformAllocation a;
    REQUIRE(GpuParticleBuffer::WriteRecord(&ring, r, &a));
    CHECK(a.Valid());
    CHECK(a.size == sizeof(SpawnRecord));
    const SpawnRecord* back = static_cast<const SpawnRecord*>(a.data);
    CHECK(back->count == 12);
    CHECK(back->seed == 7);
    CHECK(back->capacity == 100);
    // A ring with no room refuses by value and writes nothing.
    rhi::UniformRing tiny(device, 16);
    tiny.BeginFrame();
    rhi::UniformAllocation none;
    const bool log_saved = rhi::LogRhi.Enabled();
    rhi::LogRhi.SetEnabled(false);  // the full ring logs once
    bool wrote = true;
    for (u32 i = 0; i < 4 && wrote; ++i)
    {
        wrote = GpuParticleBuffer::WriteRecord(&tiny, r, &none);
    }
    rhi::LogRhi.SetEnabled(log_saved);
    CHECK_FALSE(wrote);
    CHECK_FALSE(none.Valid());
    CHECK_FALSE(GpuParticleBuffer::WriteRecord(nullptr, r, &none));
    device->EndFrame();
}

TEST_CASE("GpuParticleBuffer: a reset keeps the schedule and asks for a replay", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    GpuParticleBuffer b;
    REQUIRE(b.Init(&rig.registry, rig.host.GetDevice(), GpuBufferConfig(500)) == Status::Ok);
    const rhi::ResourceCounts first = rig.host.GetDevice()->Resources();
    SpawnRecord r;
    for (u32 i = 0; i < 20; ++i)
    {
        b.PlanStep(5, &r);
    }
    const u32 window = b.WindowCount();
    const u32 next = b.NextIndex();
    const u64 steps = b.Steps();
    CHECK(window == 100);
    CHECK_FALSE(b.NeedsReplay());
    for (u32 round = 0; round < 3; ++round)
    {
        REQUIRE(rig.Reset());
        CHECK(b.Live());
        CHECK(b.Storage().IsValid());
        CHECK(b.NeedsReplay());
        CHECK(b.WindowCount() == window);
        CHECK(b.NextIndex() == next);
        CHECK(b.Steps() == steps);
        const rhi::ResourceCounts now = rig.host.GetDevice()->Resources();
        CHECK(now.buffers == first.buffers);
        CHECK(now.device_memory_bytes == first.device_memory_bytes);
    }
    b.ClearReplay();
    CHECK_FALSE(b.NeedsReplay());
    // Planning continues from the kept schedule.
    CHECK(b.PlanStep(5, &r) == 5);
    CHECK(r.first_index == next);
    // An empty emitter needs no replay.
    GpuParticleBuffer empty;
    REQUIRE(empty.Init(&rig.registry, rig.host.GetDevice(), GpuBufferConfig(10)) == Status::Ok);
    REQUIRE(rig.Reset());
    CHECK_FALSE(empty.NeedsReplay());
}

TEST_CASE("GpuParticleBuffer: destroying the owner frees its device objects", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    const rhi::ResourceCounts first = rig.host.GetDevice()->Resources();
    {
        GpuParticleBuffer b;
        REQUIRE(b.Init(&rig.registry, rig.host.GetDevice(), GpuBufferConfig(2000)) == Status::Ok);
        CHECK(rig.host.GetDevice()->Resources().buffers == first.buffers + 1);
    }
    CHECK(rig.registry.Count() == 0);
    CHECK(rig.host.GetDevice()->Resources().buffers == first.buffers);
    CHECK(rig.Reset());  // a destroyed owner is not called
}

TEST_CASE("GpuParticleBuffer: a group stays in the window until its last particle is dead", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    GpuParticleBuffer b;
    GpuParticleBufferConfig c = GpuBufferConfig(100);
    c.lifetime_max = 0.5f;  // 30 steps at 60 per second
    REQUIRE(b.Init(&rig.registry, rig.host.GetDevice(), c) == Status::Ok);
    SpawnRecord r;
    b.PlanStep(10, &r);  // step 0: a particle born at its end (dt) lives to dt + 0.5 s, i.e. past the start of step 31
    for (u32 step = 1; step <= 31; ++step)
    {
        b.PlanStep(0, &r);
        CHECK(r.window_count == 10);  // still in the window at the start of step 31
    }
    b.PlanStep(0, &r);  // step 32
    CHECK(r.window_count == 0);
}

TEST_CASE("GpuParticleBuffer: a failed second Init leaves nothing registered", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    GpuParticleBuffer b;
    REQUIRE(b.Init(&rig.registry, rig.host.GetDevice(), GpuBufferConfig(100)) == Status::Ok);
    CHECK(rig.registry.Count() == 1);
    CHECK(b.Init(&rig.registry, rig.host.GetDevice(), GpuBufferConfig(0)) == Status::InvalidParam);
    CHECK(rig.registry.Count() == 0);
    CHECK_FALSE(b.Live());
    CHECK(rig.Reset());  // no failed owner
}

TEST_CASE("GpuParticleBuffer: a pending replay survives another reset", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    GpuParticleBuffer b;
    GpuParticleBufferConfig c = GpuBufferConfig(100);
    c.lifetime_max = 0.1f;
    REQUIRE(b.Init(&rig.registry, rig.host.GetDevice(), c) == Status::Ok);
    SpawnRecord r;
    b.PlanStep(5, &r);
    REQUIRE(rig.Reset());
    CHECK(b.NeedsReplay());
    for (u32 i = 0; i < 20; ++i)
    {
        b.PlanStep(0, &r);
    }
    CHECK(b.WindowCount() == 0);
    REQUIRE(rig.Reset());
    CHECK(b.NeedsReplay());  // not cleared by anyone but the replay
}

TEST_CASE("GpuParticleBuffer: a trail has its own arrays and budget, and keeps them over a reset", "[particles_render]")
{
    GpuBufferRig rig;
    REQUIRE(rig.Create());
    GpuParticleBuffer b;
    GpuParticleBufferConfig c = GpuBufferConfig(100);
    c.trail.points = 8;
    c.trail.step = 0.05f;
    c.max_trail_points = 799;
    CHECK(b.Init(&rig.registry, rig.host.GetDevice(), c) == Status::Budget);
    c.max_trail_points = 800;
    REQUIRE(b.Init(&rig.registry, rig.host.GetDevice(), c) == Status::Ok);
    CHECK(b.Layout().trail_points == 8);
    CHECK(b.Layout().total_bytes == b.Layout().array_bytes * (kGpuParticleArrays + 1 + 3 * 8));
    CHECK(b.TrailStride() == 3);
    SpawnRecord record;
    b.PlanStep(1, &record);
    CHECK(record.trail_points == 8);
    CHECK(record.trail_stride == 3);
    const u64 total = b.Layout().total_bytes;
    REQUIRE(rig.Reset());
    CHECK(b.Live());
    CHECK(b.Layout().total_bytes == total);
    CHECK(b.NeedsReplay());
    c.trail.points = 33;
    CHECK(b.Init(&rig.registry, rig.host.GetDevice(), c) == Status::InvalidParam);
}

TEST_CASE("GPU world backend: the null device runs on the CPU, a compute device takes emitters and rebuilds them",
          "[particles_render][simulator]")
{
    particles::EmitterDesc d;
    d.capacity = 500;
    d.lifetime = {1.0f, 1.0f};
    d.spawn.rate = 120.0f;
    particles::ParticleConfig cfg;
    constexpr u64 kFrame = 16666667;

    // The null device reports no compute.
    rhi::NullDevicePtr plain = rhi::CreateNullDevice();
    {
        GpuWorldBackend backend;
        REQUIRE(backend.Init(nullptr, plain.Get()) == Status::Ok);
        particles::ParticleWorld world(cfg, nullptr);
        world.SetGpuBackend(&backend);
        particles::ParticleHandle h;
        REQUIRE(world.Create(d, particles::EmitterOptions(), &h) == Status::Ok);
        CHECK(world.Reason(h) == particles::SimulatorReason::NoCompute);
        CHECK(world.Simulator(h) == particles::SimulatorKind::Cpu);
    }

    rhi::NullDeviceOptions options;
    options.caps.compute = true;
    rhi::NullDevicePtr device = rhi::CreateNullDevice(options);
    renderer::DeviceResources registry;
    GpuWorldBackend backend;
    REQUIRE(backend.Init(&registry, device.Get()) == Status::Ok);
    particles::ParticleWorld world(cfg, nullptr);
    world.SetGpuBackend(&backend);
    particles::ParticleHandle h;
    REQUIRE(world.Create(d, particles::EmitterOptions(), &h) == Status::Ok);
    REQUIRE(world.Simulator(h) == particles::SimulatorKind::Gpu);
    for (u32 k = 0; k < 30; ++k)
    {
        world.Update(kFrame);
    }
    CHECK(backend.PendingSteps() == 30);
    CHECK(backend.Drawn(0).window_count == 0);  // nothing is drawn before it is recorded
    auto record = [&]() -> u32
    {
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        const u32 n = backend.Record(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        CHECK(device->Submit(lists, 1) != 0);
        device->EndFrame();
        return n;
    };
    CHECK(record() >= 29);  // the first step may spawn nothing
    CHECK(backend.PendingSteps() == 0);
    const u32 window = backend.Drawn(0).window_count;
    CHECK(window >= 57);
    CHECK(*backend.RingState(0) == rhi::ResourceState::ShaderRead);

    // A list that is never recorded does not grow the queue without end.
    for (u32 k = 0; k < 2000; ++k)
    {
        world.Update(kFrame);
    }
    CHECK(backend.PendingSteps() <= cfg.max_replay_steps + cfg.max_steps_per_update);
    record();

    // Restarting the schedule keeps the particles already flying, as on the CPU.
    const u32 flying = backend.Drawn(0).window_count;
    REQUIRE(world.Restart(h) == Status::Ok);
    world.Update(kFrame);
    record();
    CHECK(backend.Drawn(0).window_count + 3 >= flying);

    registry.OnDeviceReleasing(1);
    REQUIRE(registry.OnDeviceCreated(device.Get(), 2));
    const u64 spawned = world.State(h)->stats.spawned;
    world.Update(kFrame);
    CHECK(backend.PendingSteps() == 62 + 1);  // the history (the longest lifetime) replayed, and this frame's step
    record();
    CHECK(backend.Drawn(0).window_first_index + backend.Drawn(0).window_count == world.State(h)->next_index);
    CHECK(backend.Drawn(0).window_count >= 115);
    CHECK(world.State(h)->stats.spawned - spawned <= 3);

    cfg.simulation = particles::SimulationChoice::Cpu;
    world.ApplyConfig(cfg);
    CHECK(world.Simulator(h) == particles::SimulatorKind::Cpu);
    CHECK(backend.Buffer(0) == nullptr);
    CHECK(world.State(h)->buffer.count >= 115);
    REQUIRE(world.Destroy(h) == Status::Ok);
    CHECK(registry.Count() == 1);  // the simulator alone
    CHECK(device->ErrorCount() == 0);
}

TEST_CASE("GPU world backend: a full ring keeps the CPU's indices through a switch, and a long silence is replayed",
          "[particles_render][simulator]")
{
    rhi::NullDeviceOptions options;
    options.caps.compute = true;
    rhi::NullDevicePtr device = rhi::CreateNullDevice(options);
    renderer::DeviceResources registry;
    GpuWorldBackend backend;
    REQUIRE(backend.Init(&registry, device.Get()) == Status::Ok);
    particles::ParticleConfig cfg;
    cfg.simulation = particles::SimulationChoice::Cpu;
    particles::ParticleWorld world(cfg, nullptr);
    world.SetGpuBackend(&backend);
    particles::EmitterDesc d;
    d.capacity = 100;  // full all the time: more are asked for than fit
    d.lifetime = {0.3f, 1.0f};
    d.spawn.rate = 400.0f;
    particles::ParticleHandle h;
    REQUIRE(world.Create(d, particles::EmitterOptions(), &h) == Status::Ok);
    constexpr u64 kFrame = 16666667;
    for (u32 k = 0; k < 200; ++k)
    {
        world.Update(kFrame);
    }
    cfg.simulation = particles::SimulationChoice::Auto;
    world.ApplyConfig(cfg);
    REQUIRE(world.Simulator(h) == particles::SimulatorKind::Gpu);
    CHECK(backend.Buffer(0)->NextIndex() == world.State(h)->next_index);

    auto record = [&]
    {
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        backend.Record(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        CHECK(device->Submit(lists, 1) != 0);
        device->EndFrame();
    };
    record();
    // More steps than are kept: the queue goes, nothing is recorded from the gap, and the next update replays.
    for (u32 k = 0; k < cfg.max_replay_steps + cfg.max_steps_per_update + 1; ++k)  // one too many
    {
        world.Update(kFrame);
    }
    const u32 drawn = backend.Drawn(0).first_index;
    record();
    CHECK(backend.Drawn(0).first_index == drawn);
    world.Update(kFrame);
    CHECK(backend.PendingSteps() == 62 + 1);
    record();
    CHECK(backend.Buffer(0)->NextIndex() == world.State(h)->next_index);

    // A reset while the window is empty: the new ring starts in no state.
    REQUIRE(world.Stop(h) == Status::Ok);
    for (u32 k = 0; k < 100; ++k)
    {
        world.Update(kFrame);
    }
    record();
    registry.OnDeviceReleasing(1);
    REQUIRE(registry.OnDeviceCreated(device.Get(), 2));
    REQUIRE(world.Burst(h, 10) == Status::Ok);
    world.Update(kFrame);
    record();
    CHECK(device->ErrorCount() == 0);
    CHECK(backend.Drawn(0).window_count >= 10);
}

TEST_CASE("Particle draws: one per emitter with particles, from the simulator that holds them",
          "[particles_render][simulator]")
{
    rhi::NullDeviceOptions options;
    options.caps.compute = true;
    rhi::NullDevicePtr device = rhi::CreateNullDevice(options);
    GpuWorldBackend backend;
    REQUIRE(backend.Init(nullptr, device.Get()) == Status::Ok);
    particles::ParticleWorld world(particles::ParticleConfig(), nullptr);
    world.SetGpuBackend(&backend);
    particles::EmitterEntry entry;
    entry.blend = particles::BlendMode::Additive;
    particles::EmitterDesc d;
    d.spawn.rate = 600.0f;
    particles::ParticleHandle gpu;
    particles::ParticleHandle cpu;
    particles::ParticleHandle empty;
    REQUIRE(world.Create(d, particles::EmitterOptions(), &gpu) == Status::Ok);
    d.collision.mode = particles::CollisionMode::World;  // stays on the CPU
    REQUIRE(world.Create(d, particles::EmitterOptions(), &cpu) == Status::Ok);
    d.spawn.rate = 0.0f;
    REQUIRE(world.Create(d, particles::EmitterOptions(), &empty) == Status::Ok);
    world.Update(16666667);
    world.Update(16666667);
    const particles::ParticleInstance visible[] = {{ecs::Entity(), gpu, &entry},
                                                   {ecs::Entity(), cpu, &entry},
                                                   {ecs::Entity(), empty, &entry},
                                                   {ecs::Entity(), particles::ParticleHandle(), &entry}};
    Vector<ParticleDraw> draws;
    auto collect = [&]
    {
        draws.Clear();
        CollectParticleDraws(world, &backend, Span<const particles::ParticleInstance>(visible, 4), nullptr, nullptr,
                             &draws);
    };
    collect();
    REQUIRE(draws.Size() == 1);  // the GPU ring has nothing recorded yet
    CHECK(draws[0].cpu == &world.State(cpu)->buffer);
    device->BeginFrame();
    rhi::CommandList* list = device->CreateCommandList();
    list->Begin();
    backend.Record(list);
    list->End();
    rhi::CommandList* lists[] = {list};
    REQUIRE(device->Submit(lists, 1) != 0);
    device->EndFrame();
    collect();
    REQUIRE(draws.Size() == 2);
    CHECK(draws[0].gpu == backend.Buffer(gpu.index));
    CHECK(draws[0].record.window_count == backend.Drawn(gpu.index).window_count);
    CHECK(draws[0].ring_state == backend.RingState(gpu.index));
    CHECK(draws[0].blend == particles::BlendMode::Additive);
    CHECK(draws[0].desc == world.Description(gpu));
    CHECK(draws[0].origin.x == 0.0f);  // a world-space emitter's particles are where they say
    particles::EmitterDesc local = *world.Description(gpu);
    local.space = particles::SimulationSpace::Local;
    REQUIRE(world.SetParameter(gpu, local) == Status::Ok);
    REQUIRE(world.SetTransform(gpu, Vec3(3.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f)) == Status::Ok);
    collect();
    CHECK(draws[0].origin.x == 3.0f);
}

TEST_CASE("GPU world backend: linked emitters record cleanly, through a reset and a split",
          "[particles_render][simulator]")
{
    rhi::NullDeviceOptions options;
    options.caps = rhi::CreateNullDevice()->Caps();
    options.caps.compute = true;
    options.caps.shader_format = rhi::ShaderFormat::Spirv;
    rhi::NullDevicePtr device = rhi::CreateNullDevice(options);
    GpuWorldBackend backend;
    REQUIRE(backend.Init(nullptr, device.Get()) == Status::Ok);
    particles::ParticleConfig cfg;
    particles::ParticleWorld world(cfg, nullptr);
    world.SetGpuBackend(&backend);
    particles::EmitterDesc parent;
    parent.capacity = 100;
    parent.spawn.rate = 120.0f;
    parent.lifetime = {0.2f, 0.2f};
    particles::EmitterDesc child;
    child.capacity = 200;
    child.spawn.rate = 0.0f;
    child.lifetime = {0.2f, 0.2f};
    particles::ParticleHandle p;
    particles::ParticleHandle c;
    REQUIRE(world.Create(parent, particles::EmitterOptions(), &p) == Status::Ok);
    REQUIRE(world.Create(child, particles::EmitterOptions(), &c) == Status::Ok);
    particles::SubEmitterLink link;
    REQUIRE(world.Link(p, link, c) == Status::Ok);
    REQUIRE(world.Simulator(p) == particles::SimulatorKind::Gpu);
    REQUIRE(world.Simulator(c) == particles::SimulatorKind::Gpu);
    const auto frame = [&]()
    {
        world.Update(33333334);
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        backend.Record(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
        device->EndFrame();
    };
    for (u32 i = 0; i < 20; ++i)
    {
        frame();
    }
    CHECK(device->ErrorCount() == 0);
    CHECK(world.Count(c) == child.capacity);
    // Reading its events takes the parent off the GPU, and the child goes with it.
    REQUIRE(world.SetEvents(p, particles::ParticleEventBit(particles::ParticleEventKind::Death)) == Status::Ok);
    CHECK(world.Reason(p) == particles::SimulatorReason::Events);
    CHECK(world.Reason(c) == particles::SimulatorReason::Linked);
    frame();
    REQUIRE(world.SetEvents(p, 0) == Status::Ok);
    CHECK(world.Simulator(c) == particles::SimulatorKind::Gpu);
    for (u32 i = 0; i < 5; ++i)
    {
        frame();
    }
    // The parent gone, the child keeps what it has for its lifetime, then counts as empty.
    REQUIRE(world.Destroy(p) == Status::Ok);
    frame();
    CHECK(world.Count(c) == child.capacity);
    for (u32 i = 0; i < 30; ++i)
    {
        frame();
    }
    CHECK(world.Count(c) == 0);
    CHECK(device->ErrorCount() == 0);
}

TEST_CASE("GPU world backend: after a reset to another device, a new emitter is made on that device",
          "[particles_render][simulator]")
{
    rhi::NullDeviceOptions options;
    options.caps.compute = true;
    rhi::NullDevicePtr first = rhi::CreateNullDevice(options);
    rhi::NullDevicePtr second = rhi::CreateNullDevice(options);
    renderer::DeviceResources registry;
    GpuWorldBackend backend;
    REQUIRE(backend.Init(&registry, first.Get()) == Status::Ok);
    particles::ParticleWorld world(particles::ParticleConfig(), nullptr);
    world.SetGpuBackend(&backend);

    registry.OnDeviceReleasing(1);
    REQUIRE(registry.OnDeviceCreated(second.Get(), 2));
    const u64 on_first = first->Resources().buffers;

    particles::EmitterDesc d;
    d.capacity = 64;
    d.lifetime = {1.0f, 1.0f};
    particles::ParticleHandle h;
    REQUIRE(world.Create(d, particles::EmitterOptions(), &h) == Status::Ok);
    CHECK(world.Simulator(h) == particles::SimulatorKind::Gpu);
    CHECK(first->Resources().buffers == on_first);  // nothing on the device that was released
    REQUIRE(world.Destroy(h) == Status::Ok);
}

namespace
{

// A parent that spawns for ever and a child of it, on a null device with compute.
struct GpuFamily
{
    rhi::NullDevicePtr device;
    GpuWorldBackend backend;
    particles::ParticleWorld world{particles::ParticleConfig(), nullptr};
    particles::EmitterDesc child_desc;
    particles::ParticleHandle parent;
    particles::ParticleHandle child;

    GpuFamily()
    {
        rhi::NullDeviceOptions options;
        options.caps = rhi::CreateNullDevice()->Caps();
        options.caps.compute = true;
        options.caps.shader_format = rhi::ShaderFormat::Spirv;
        device = rhi::CreateNullDevice(options);
        REQUIRE(backend.Init(nullptr, device.Get()) == Status::Ok);
        world.SetGpuBackend(&backend);
        particles::EmitterDesc d;
        d.capacity = 100;
        d.spawn.rate = 120.0f;
        d.lifetime = {0.2f, 0.2f};
        child_desc.capacity = 200;
        child_desc.spawn.rate = 0.0f;
        child_desc.lifetime = {1.0f, 1.0f};
        REQUIRE(world.Create(d, particles::EmitterOptions(), &parent) == Status::Ok);
        REQUIRE(world.Create(child_desc, particles::EmitterOptions(), &child) == Status::Ok);
        REQUIRE(world.Link(parent, particles::SubEmitterLink(), child) == Status::Ok);
        REQUIRE(world.Simulator(child) == particles::SimulatorKind::Gpu);
    }
    void Frames(u32 frames, u64 nanos = 33333334)
    {
        for (u32 i = 0; i < frames; ++i)
        {
            world.Update(nanos);
            device->BeginFrame();
            rhi::CommandList* list = device->CreateCommandList();
            list->Begin();
            backend.Record(list);
            list->End();
            rhi::CommandList* lists[] = {list};
            REQUIRE(device->Submit(lists, 1) != 0);
            device->EndFrame();
        }
    }
};

}  // namespace

TEST_CASE("GPU world backend: a child given a longer life is not called empty while its particles live",
          "[particles_render][simulator]")
{
    GpuFamily f;
    f.Frames(10);
    f.child_desc.lifetime = {5.0f, 5.0f};
    REQUIRE(f.world.SetParameter(f.child, f.child_desc) == Status::Ok);
    f.Frames(10);
    REQUIRE(f.world.Stop(f.parent) == Status::Ok);
    f.Frames(90);  // three seconds: longer than the old life, shorter than the new
    CHECK(f.world.Count(f.child) == 200);
}

TEST_CASE("GPU world backend: a burst on a child whose parent went keeps the particles it has",
          "[particles_render][simulator]")
{
    GpuFamily f;
    f.Frames(10);
    REQUIRE(f.world.Destroy(f.parent) == Status::Ok);
    f.Frames(2);
    REQUIRE(f.world.Burst(f.child, 3) == Status::Ok);
    f.Frames(1, 16666667);                 // one step: the one with the burst
    CHECK(f.world.Count(f.child) == 200);  // the whole ring is still stepped and drawn
    CHECK(f.backend.Drawn(1).window_count == 200);
    CHECK(f.backend.Drawn(1).count == 3);  // and the burst is born in it
    f.Frames(60);                          // past the old particles: the window is the burst's own
    CHECK(f.world.Count(f.child) < 200);
}

TEST_CASE("GPU world backend: a burst on an orphaned child counts for as long as it lives",
          "[particles_render][simulator]")
{
    GpuFamily f;
    f.Frames(10);
    REQUIRE(f.world.Destroy(f.parent) == Status::Ok);
    f.Frames(62, 16666667);  // to the last step the old particles count: a second's steps and two
    REQUIRE(f.world.Count(f.child) == 200);
    REQUIRE(f.world.Burst(f.child, 3) == Status::Ok);
    f.Frames(1, 16666667);
    CHECK(f.world.Count(f.child) == 200);
}
