# Tutorial: Which Simulator Runs

**Goal:** Find out whether an emitter runs on the GPU or the CPU, why, and switch while it plays.

**You need:** [Your First Effect](your-first-effect.md). Background: [Particles](../guide/particles.md), "Which simulator runs".

## The idea

One description, two **simulators**. With `particles.simulation` at `auto` (the default) an emitter runs on the GPU when the device and the emitter allow it, and on the CPU otherwise. `cpu` forces the CPU; `gpu` asks for the GPU and falls back with a reason where it cannot.

| | CPU | GPU |
|---|---|---|
| needs a device | no | compute shaders |
| state hash, equal at any thread count | yes | no |
| physics-world collision, mesh-surface shapes, events read by the game | yes | no: such an emitter runs on the CPU |
| a million particles | several threads' work | cheap |

A switch keeps no particle data to copy. The newest steps are computed again on the other side (a **replay**) from the description, the seed and the schedule, which the world remembers once `KeepHistory` has been called. The same happens after a device reset. A sub-emitter is not replayed: it starts empty.

## Steps

1. **Make a device and a GPU backend.** This program uses the null device with compute turned on, which records the work without running it; a program with a window passes its real device.
2. **Give the backend to the world** before creating emitters.
3. **Ask** `Simulator` and `Reason`.
4. **Switch** with `ApplyConfig`, and record the backend's planned steps into each frame's command list.

## Complete code

```cpp compile run standalone
#include "log/output.h"
#include "particles/particle_world.h"
#include "particles_render/gpu_world_backend.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::particles;

int main() {
    // Step 1
    rhi::NullDeviceOptions options;
    options.caps.compute = true;
    rhi::NullDevicePtr device = rhi::CreateNullDevice(options);
    particles_render::GpuWorldBackend backend;
    if (backend.Init(nullptr, device.Get()) != Status::Ok) {
        return 1;
    }

    // Step 2
    ParticleConfig config;
    ParticleWorld world(config, nullptr);
    world.KeepHistory();
    world.SetGpuBackend(&backend);
    EmitterDesc smoke;
    smoke.capacity = 1000;
    smoke.spawn.rate = 100.0f;
    smoke.lifetime = {2.0f, 2.0f};
    ParticleHandle h;
    if (world.Create(smoke, EmitterOptions(), &h) != Status::Ok) {
        return 1;
    }

    // Step 3
    const auto report = [&]() {
        out::Print("%s (%s)\n", world.Simulator(h) == SimulatorKind::Gpu ? "GPU" : "CPU",
                   SimulatorReasonName(world.Reason(h)));
    };
    report();

    // Step 4: one frame: step the world, then record what the GPU has to do.
    const auto frame = [&]() {
        world.Update(16666667);
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        backend.Record(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        device->Submit(lists, 1);
        device->EndFrame();
    };
    for (int i = 0; i < 60; ++i) {
        frame();
    }
    config.simulation = SimulationChoice::Cpu;
    world.ApplyConfig(config);
    report();
    frame();
    out::Print("particles carried over: %s\n", world.Count(h) > 90 ? "yes" : "no");
    return 0;
}
```

```output
GPU (gpu)
CPU (the setting asks for the cpu)
particles carried over: yes
```

A program with a renderer also draws them: `particles_render::CollectParticleDraws` gathers one draw per emitter from whichever simulator holds it, and `ParticlePass` draws them after the lighting. The demo program `particles_demo` does exactly that, and its `S` key switches the simulator while it runs.

## Where next

[Particles](../guide/particles.md) is the reference.
