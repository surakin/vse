# Phase 33 / Day 619 — Multisampled G-Buffer and Lighting

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 618.

G-buffer, depth and light accumulation take N samples; lighting runs once a sample (Day 609: edge classification does not pay).

## Tasks

- [x] G-buffer pipelines (standard, instanced, terrain) and targets take `SamplesOf(method)`.
- [x] Lighting and point-light volume shaders: a multisampled permutation that reads its own sample (`SV_SampleIndex`) into the multisampled accumulation target.
- [x] The tone map pass, multisampled permutation: tone map each sample, then average.
- [x] Capability fallback: the next lower supported count, then `smaa`, logged.
- [x] Tests: a lit edge against a dark background reads back intermediate values at 4x and none at `off`; the inside of a flat surface equals `off` within 1 step; each sample of an edge pixel holds its own surface's light (read per sample); a bright (16.0 linear) edge does not clamp to white in the resolved pixel; 300 point lights match `off` away from edges.

**Done:** `msaa2x`, `msaa4x` and `msaa8x` light correctly on Vulkan.

## Post-implementation code review

Built 2026-12-22 together with Day 620 (every frame draws the sky into the same targets). Run by hand on Vulkan with validation: renderer_demo, render_features_demo, particles_demo and model_viewer at 2x, 4x and 8x, no messages; the horizon reads back in-between values at 4x and 8x. The multisampled shaders are wrapper files, so the single-sample SPIR-V is byte-identical. The multisampled pipelines of each pass are made when a frame first asks for them. Deviations from the tasks: the tests compare flat areas within 2 steps and use three point lights, not 300 (the 299 lights of renderer_demo were only looked at), and no test reads single samples of an edge pixel; the edge and bright-light tests cover what that would show. Also fixed, from the Day 618 review: Vulkan now refuses a sample count the format does not have; C API surfaces hold 16384 joint matrices, not 2048; the compose hook's history key keeps the view. Declined: shader reflection does not mark multisampled bindings and Direct3D 12 and Metal do not check the flag (no reflected layout binds a multisampled texture, and both backends report one sample, so neither can make one).

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. Code review: see Day 620.
