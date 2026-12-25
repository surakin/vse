# Phase 35 / Day 655 — The Atlas and Spot Lights

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 654.

Many lights share one texture.

## Tasks

- [ ] `ShadowAtlas` (CPU): a quadtree of power-of-two tiles; allocate, free, resize; the same requests give the same places every run.
- [ ] The size a light asks for, from its radius on screen, with the quarter-step margin before it changes; when full, sizes are halved from the least important up, then lights are left out, counted and logged once.
- [ ] The atlas texture: owned by the pass, kept between frames, remade on a reset or a change of preset with every tile marked as undrawn.
- [ ] Spot lights: a tile each, drawn every frame for now; `point_light.frag` and its multisampled form compare inside the cone.
- [ ] Tests of the allocator: random requests never overlap and never leak; a light on a size boundary keeps its tile; 200 lights in a small atlas degrade in the documented order.
- [ ] GPU tests: a box under a spot light against a ray test; two lights with neighbouring tiles do not bleed into each other; the reset rig.

**Done:** Spot lights cast, and a full atlas degrades in a fixed, counted order.
