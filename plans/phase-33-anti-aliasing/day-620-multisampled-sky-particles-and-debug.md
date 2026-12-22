# Phase 33 / Day 620 — Sky, Particles, Terrain and Debug Drawing

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 619.

Everything else that draws into these targets takes the sample count.

## Tasks

- [ ] Sky pass at N samples (edges against the sky resolve).
- [ ] Particle pass (sprites, lit, meshes, trails, debug): pipelines take the accumulation's sample count; depth test and soft fade read sample 0 (documented).
- [ ] Physics, navigation and particle debug lines and any other `after_lighting` user: the hook is told the sample count.
- [ ] The G-buffer debug view shows sample 0.
- [ ] Tests: geometry edges against the sky are intermediate; particles draw at 4x with validation clean; switch across all six methods and `render_scale` 0.5, 1 and 2, with a device reset between, resource counts unchanged; `msaa` with a null device limited to 1 sample falls back to `smaa`.
- [ ] Reference images for `msaa4x`.

**Done:** Every demo runs under every method on Vulkan with validation clean.

## Post-implementation code review

(To be filled in when the day is done.)
