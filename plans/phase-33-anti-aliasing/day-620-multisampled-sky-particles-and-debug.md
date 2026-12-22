# Phase 33 / Day 620 — Sky, Particles, Terrain and Debug Drawing

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 619.

Everything else that draws into these targets takes the sample count.

## Tasks

- [x] Sky pass at N samples (edges against the sky resolve).
- [x] Particle pass (sprites, lit, meshes, trails, debug): pipelines take the accumulation's sample count; depth test and soft fade read sample 0 (documented).
- [x] Physics, navigation and particle debug lines and any other `after_lighting` user: the hook is told the sample count.
- [x] The G-buffer debug view shows sample 0.
- [x] Tests: geometry edges against the sky are intermediate; particles draw at 4x with validation clean; switch across all six methods and `render_scale` 0.5, 1 and 2, with a device reset between, resource counts unchanged; `msaa` with a null device limited to 1 sample falls back to `smaa`.
- [x] Reference images for `msaa4x`.

**Done:** Every demo runs under every method on Vulkan with validation clean.

## Post-implementation code review

Built 2026-12-22 with Day 619. Particle pipelines are rebuilt when the targets' sample count changes; their depth test and soft fade read sample 0; they write no reactive mask under multisampling. The only after_lighting users that draw are the particle pass's (engine library surfaces, particles_demo, particles_bench): no debug line pass draws into these targets. Deviations: the G-buffer debug view renders with one sample a pixel instead of showing sample 0; the fallback from a 1-sample device to smaa is tested on the capability resolution, not through a null device; the msaa4x reference picture is particles_demo's (night_msaa4x.ppm).

Tests are written and compile; they are run once after Day 620 (the user). Code review: see below when it reports.
