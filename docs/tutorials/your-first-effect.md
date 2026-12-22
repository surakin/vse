# Tutorial: Your First Effect

**Goal:** Describe a fountain of sparks, store it as an asset, play it from an entity and watch its count.

**You need:** a built tree. Background: [Particles](../guide/particles.md).

## The idea

An **emitter** describes one stream of particles: how many, how long they live, where they start, how fast they go, what pulls at them. An **effect** is up to 32 emitters stored in one asset. A **particle world** plays emitters; a **particle system** does it for entities of an ECS world.

A particle is not an object. It is one slot of a fixed-size **ring buffer** per emitter, filled in the order particles are born. The ring never grows: when it is full, new particles are refused and counted.

## The text source

An effect is usually written as a `.particles.src` file and minted by the asset minter:

```
# fountain.particles.src
id 5af1000000000f01
emitter water
  capacity 500
  lifetime 1.0 1.5
  rate 200
  shape cone 0.3 0.1
  speed 4 5
  size 0.05 0.08
  colour 0.5 0.7 1.0 1
  force gravity 0 -9.81 0
```

```
asset_mint bake-particles fountain.particles.src fountain.particles
```

The program below builds the same effect in code instead, so that it runs on its own.

## Steps

1. **Describe the emitter.** An `EmitterEntry` is a name, how it is drawn (`blend`, `look`) and the `EmitterDesc` that moves it.
2. **Mint it.** `particles::WriteBlob` writes the asset's bytes, the same bytes every time for the same input.
3. **Load it.** Mount a backend in a resource manager and register the particle loader.
4. **Play it.** Make a `ParticleWorld`, a `ParticleSystem` over it, and give an entity a `ParticleEmitter` component that names the asset.
5. **Update once a frame.** `system.Update(entities, dt)` creates emitters for new entities, moves them with their transforms and steps the particles in fixed steps.
6. **Read the state.** The system writes a `ParticleState` component on the entity.

## Complete code

```cpp compile run standalone
#include "asset/cpu_loaders.h"
#include "asset/memory_backend.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "log/output.h"
#include "particles/particle_loader.h"
#include "particles/particle_system.h"

using namespace vse;
using namespace vse::particles;

int main() {
    // Step 1
    EmitterEntry water;
    water.name[0] = 'w';
    water.blend = BlendMode::Alpha;
    water.desc.capacity = 500;
    water.desc.lifetime = {1.0f, 1.5f};
    water.desc.spawn.rate = 200.0f;
    water.desc.shape.kind = ShapeKind::Cone;
    water.desc.shape.angle = 0.3f;
    water.desc.shape.radius = 0.1f;
    water.desc.speed = {4.0f, 5.0f};
    water.desc.size = {0.05f, 0.08f};
    water.desc.force_count = 1;
    water.desc.forces[0].kind = ForceKind::Gravity;
    water.desc.forces[0].vector = Vec3(0.0f, -9.81f, 0.0f);

    // Step 2
    asset::TypeRegistry types;
    const asset::ResourceId id = asset::ResourceId::FromValue(0x5af1000000000f01ull);
    Vector<byte> blob;
    if (WriteBlob(types, id, Span<const EmitterEntry>(&water, 1), &blob) != Status::Ok) {
        return 1;
    }

    // Step 3
    asset::HostMemoryBackend backend(types, u64{1} << 20);
    asset::ManagerConfig config;
    config.buffer_pool_bytes = u64{1} << 20;
    asset::ResourceManager manager(types, config);
    asset::RegisterCpuLoaders(&manager);
    RegisterParticleLoader(&manager);
    if (!manager.Mount("/", &backend, 0).Ok() || !backend.Add(id, ByteSpan(blob.Data(), blob.Size())).Ok()) {
        return 1;
    }

    // Step 4
    ParticleWorld particles(ParticleConfig(), nullptr);  // no scheduler: the caller's thread does the work
    ParticleSystem system(&particles, &manager);
    ecs::World entities;
    ParticleEmitter emitter;
    emitter.asset = id.Value();
    ecs::LocalTransform local;
    ecs::WorldTransform placed;
    placed.matrix = local.ToMatrix();
    placed.position = local.position;
    const ecs::Entity fountain = entities.Create(local, placed, emitter);

    // Step 5: two seconds at 60 frames a second.
    for (int frame = 0; frame < 120; ++frame) {
        system.Update(entities, 1.0f / 60.0f);
    }

    // Step 6
    const ParticleState* state = entities.Get<ParticleState>(fountain);
    if (state == nullptr) {
        return 1;
    }
    out::Print("live particles after 2 s: %s\n", state->live > 200 && state->live <= 500 ? "as expected" : "wrong");
    return 0;
}
```

```output
live particles after 2 s: as expected
```

At 200 particles a second living 1.0 to 1.5 seconds, about 250 are alive at once, well inside the ring of 500.

## If something is wrong

| Symptom | Cause |
|---|---|
| no particles at all | the entity has no `WorldTransform`, the asset id is wrong, or `particles.enabled` is false; `ParticleState::status` says which state it is in |
| the minter refuses the source | a line it does not know, a repeated line or a value outside the limits; it prints the file and line |
| fewer particles than `rate` times `lifetime` | the ring is full: raise `capacity` (the world's `dropped` figure counts the refusals) |
| nothing happens off screen | `ParticleEmitter::offscreen` and `cull_distance` decide what an emitter out of sight does |

## Where next

[Fire, Smoke and Sparks](fire-smoke-and-sparks.md) gives an effect its looks, and [Particles](../guide/particles.md) lists every line of the source.
