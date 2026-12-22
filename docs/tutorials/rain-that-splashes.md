# Tutorial: Rain That Splashes

**Goal:** Drop rain on a floor, make each drop splash where it lands, and know what more rain would cost.

**You need:** [Fire, Smoke and Sparks](fire-smoke-and-sparks.md). Background: [Particles](../guide/particles.md).

## The idea

A particle can **collide**. Two kinds of thing can be hit:

| `CollisionMode` | What is hit | Where it runs |
|---|---|---|
| `Planes` | the planes, spheres and boxes of an `AnalyticCollision` you fill | CPU and GPU |
| `World` | that set and the physics world, its height fields (terrain) included | CPU only |

On a hit a particle dies (`Kill`), `Bounce`s or `Stick`s. A hit is also an event, so a sub-emitter can spawn the splash there.

## Steps

1. **Describe the drops:** a box high up, no initial speed, gravity, and `Planes` collision that kills.
2. **Describe the splash** as a child, and link it on `Collision`.
3. **Fill the collision set** with one plane and give it to the world. It must outlive the world's use of it.
4. **Run**, then read the figures.

For rain over terrain or anything else in the physics world, use `CollisionMode::World` and give the world a `particles_physics::PhysicsCollision` over your `physics::PhysicsWorld` as the second argument of `SetCollision`.

## Complete code

```cpp compile run standalone
#include "log/output.h"
#include "particles/particle_world.h"

using namespace vse;
using namespace vse::particles;

int main() {
    // Step 1
    EmitterDesc drops;
    drops.capacity = 2000;
    drops.spawn.rate = 500.0f;
    drops.lifetime = {2.0f, 2.0f};
    drops.shape.kind = ShapeKind::Box;
    drops.shape.extent = Vec3(5.0f, 0.1f, 5.0f);
    drops.speed = {0.0f, 0.0f};
    drops.force_count = 1;
    drops.forces[0].kind = ForceKind::Gravity;
    drops.forces[0].vector = Vec3(0.0f, -9.81f, 0.0f);
    drops.collision.mode = CollisionMode::Planes;
    drops.collision.response = CollisionResponse::Kill;

    // Step 2
    EmitterDesc splash;
    splash.capacity = 2000;
    splash.spawn.rate = 0.0f;
    splash.lifetime = {0.15f, 0.35f};
    splash.speed = {0.8f, 1.6f};
    splash.spread = 1.2f;
    SubEmitterLink on_hit;
    on_hit.kind = ParticleEventKind::Collision;
    on_hit.count = 3;

    // Step 3
    AnalyticCollision floor;
    if (floor.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f) != Status::Ok) {
        return 1;
    }
    ParticleWorld world(ParticleConfig(), nullptr);
    world.SetCollision(&floor, nullptr);
    EmitterOptions high;
    high.position = Vec3(0.0f, 5.0f, 0.0f);
    ParticleHandle rain;
    ParticleHandle splashes;
    if (world.Create(drops, high, &rain) != Status::Ok || world.Create(splash, EmitterOptions(), &splashes) != Status::Ok ||
        world.Link(rain, on_hit, splashes) != Status::Ok) {
        return 1;
    }

    // Step 4: three seconds.
    for (int frame = 0; frame < 180; ++frame) {
        world.Update(16666667);
    }
    const WorldStats stats = world.Stats();
    out::Print("drops hit the floor: %s; splashes: %s\n", stats.collisions > 0 ? "yes" : "no",
               world.Count(splashes) > 0 ? "yes" : "no");
    return 0;
}
```

```output
drops hit the floor: yes; splashes: yes
```

## The cost of a lot of rain

The limits come first: a world keeps at most `particles.max_particles_cpu` (100,000) live particles on the CPU and `particles.max_particles` (1,000,000) on the GPU, and one emitter's ring at most `particles.max_per_emitter` (100,000). Raise the settings before you raise a capacity past them.

The measured figures are in [Particles, "Cost"](../guide/particles.md#cost). As a guide, a step of a million simple particles takes a few milliseconds on one CPU thread and well under one on a desktop GPU. An emitter is one job, so split heavy rain into several emitters to use several threads. On screen, overdraw costs more than the count: many large quads over each other are expensive, many small drops are not.

## If something is wrong

| Symptom | Cause |
|---|---|
| drops fall through the floor | the emitter's collision mode is `Off`, or `SetCollision` was not called |
| rain over terrain ignores the terrain | the mode is `Planes`; use `World` and give the physics collision |
| no splashes | the link is on `Death` while the drops are still alive, or the splash's ring is full |
| the splashes differ between runs on the GPU | expected: see [Which Simulator Runs](which-simulator-runs.md) |

## Where next

[Which Simulator Runs](which-simulator-runs.md).
