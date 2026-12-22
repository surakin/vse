# Phase 33 / Day 618 — Multisampled G-Buffer and Lighting

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 617.

G-buffer, depth and light accumulation take N samples; lighting does the extra work only on edges (as Day 609 measured).

## Tasks

- [ ] G-buffer pipelines (standard, instanced, terrain) and targets take `SamplesOf(method)`.
- [ ] Lighting and point-light volume shaders: multisampled permutations reading each sample; edge pixels lit per sample, others once, by the rule the spec records. The accumulation target is multisampled.
- [ ] The tone map pass, multisampled permutation: tone map each sample, then average.
- [ ] Capability fallback: the next lower supported count, then `smaa`, logged.
- [ ] Tests: a lit edge against a dark background reads back intermediate values at 4x and none at `off`; the inside of a flat surface equals `off` within 1 step; a bright (16.0 linear) edge does not clamp to white in the resolved pixel; 300 point lights match `off` away from edges.

**Done:** `msaa2x`, `msaa4x` and `msaa8x` light correctly on Vulkan.

## Post-implementation code review

(To be filled in when the day is done.)
