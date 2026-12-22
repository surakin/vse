# Tutorial: Fire, Smoke and Sparks

**Goal:** See how the emitters of a campfire differ, then build the part that links two of them: sparks that leave ash behind when they die.

**You need:** [Your First Effect](your-first-effect.md). Background: [Particles](../guide/particles.md).

## The idea

A campfire is several emitters (here flames, smoke and sparks, and the ash of the sparks) that differ in what they do and how they look:

| Emitter | Movement | Look |
|---|---|---|
| flames | short lived, rising | additive blending and an `intensity` above 1, so they glow |
| smoke | slow, long lived, growing | alpha blending, `lit`, so the scene's lights colour it; `soft`, so it fades into what it touches |
| sparks | fast, pulled down | additive, stretched along their velocity |
| ash | born where a spark dies | a **sub-emitter**: it has no rate of its own |

In the text source the sparks and their ash are:

```
emitter sparks
  capacity 200
  rate 30
  lifetime 0.8 1.6
  speed 3 5
  spread 0.35
  force gravity 0 -4 0
  align velocity
  stretch 0.05 4
  blend additive
  intensity 3
  sub death ash 2 1 0.2
emitter ash
  capacity 600
  rate 0
  lifetime 0.3 0.7
  speed 0.2 0.6
  spread 3.14
```

**Curves over life** shape each particle over its age, from 0 at birth to 1 at death: `size_curve`, `alpha_curve`, `speed_curve`, and `stop` for the colour. A flame that shrinks and fades out is two lines of `size_curve` and `alpha_curve`.

## Steps

1. **Describe the parent** (the sparks) and **the child** (the ash). A child has no rate and no bursts.
2. **Link them** with a `SubEmitterLink`: on `Death`, two particles, inheriting part of the velocity.
3. **Create both** in a `ParticleWorld` and call `Link`. An effect asset carries its links itself, and a `ParticleSystem` makes them for you.
4. **Update** and count.

## Complete code

```cpp compile run standalone
#include "log/output.h"
#include "particles/particle_world.h"

using namespace vse;
using namespace vse::particles;

int main() {
    // Step 1
    EmitterDesc sparks;
    sparks.capacity = 200;
    sparks.spawn.rate = 30.0f;
    sparks.lifetime = {0.8f, 1.6f};
    sparks.speed = {3.0f, 5.0f};
    sparks.spread = 0.35f;
    sparks.force_count = 1;
    sparks.forces[0].kind = ForceKind::Gravity;
    sparks.forces[0].vector = Vec3(0.0f, -4.0f, 0.0f);

    EmitterDesc ash;
    ash.capacity = 600;
    ash.spawn.rate = 0.0f;
    ash.lifetime = {0.3f, 0.7f};
    ash.speed = {0.2f, 0.6f};
    ash.spread = 3.14f;

    // Step 2
    SubEmitterLink on_death;
    on_death.kind = ParticleEventKind::Death;
    on_death.count = 2;
    on_death.inherit = 0.2f;

    // Step 3
    ParticleWorld world(ParticleConfig(), nullptr);
    ParticleHandle parent;
    ParticleHandle child;
    if (world.Create(sparks, EmitterOptions(), &parent) != Status::Ok ||
        world.Create(ash, EmitterOptions(), &child) != Status::Ok ||
        world.Link(parent, on_death, child) != Status::Ok) {
        return 1;
    }

    // Step 4
    for (int frame = 0; frame < 30; ++frame) {
        world.Update(16666667);  // one frame of 1/60 s, in nanoseconds
    }
    out::Print("before a spark has died: %u ash\n", world.Count(child));
    for (int frame = 0; frame < 150; ++frame) {
        world.Update(16666667);
    }
    out::Print("after sparks have died: ash %s\n", world.Count(child) > 0 ? "is there" : "is missing");
    return 0;
}
```

```output
before a spark has died: 0 ash
after sparks have died: ash is there
```

## Things to know

- A frame longer than `particles.max_steps_per_update` steps loses the rest, so a test that wants every step passes short frames.
- A chain of sub-emitters is at most three emitters long, without cycles.
- On the GPU the children's slots follow the order the shader noted the parents' events: the counts are those of the CPU, but which child starts where may differ.
- Additive particles need no sorting. Alpha-blended ones are sorted back to front; the particles of two emitters never interleave, so looks that must cross belong in one emitter.

## Where next

[Rain That Splashes](rain-that-splashes.md) uses collisions as the events.
