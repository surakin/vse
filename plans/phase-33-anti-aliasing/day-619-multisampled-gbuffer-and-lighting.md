# Phase 33 / Day 619 — Multisampled G-Buffer and Lighting

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 618.

G-buffer, depth and light accumulation take N samples; lighting runs once a sample (Day 609: edge classification does not pay).

## Tasks

- [ ] G-buffer pipelines (standard, instanced, terrain) and targets take `SamplesOf(method)`.
- [ ] Lighting and point-light volume shaders: a multisampled permutation that reads its own sample (`SV_SampleIndex`) into the multisampled accumulation target.
- [ ] The tone map pass, multisampled permutation: tone map each sample, then average.
- [ ] Capability fallback: the next lower supported count, then `smaa`, logged.
- [ ] Tests: a lit edge against a dark background reads back intermediate values at 4x and none at `off`; the inside of a flat surface equals `off` within 1 step; each sample of an edge pixel holds its own surface's light (read per sample); a bright (16.0 linear) edge does not clamp to white in the resolved pixel; 300 point lights match `off` away from edges.

**Done:** `msaa2x`, `msaa4x` and `msaa8x` light correctly on Vulkan.

## Post-implementation code review

(To be filled in when the day is done.)
