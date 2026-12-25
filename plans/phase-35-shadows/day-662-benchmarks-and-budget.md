# Phase 35 / Day 662 — Benchmarks and the Budget

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 661.

Hold the phase to its numbers.

## Tasks

- [ ] `renderer_bench --section shadows`: GPU and CPU time and memory for each preset, for the sun, for 1, 15 and 64 point lights, still and moving, 1,000 and 10,000 objects.
- [ ] Thread scaling of gathering and recording at 1, 2, 4, 8 and 16 threads. If it does not scale, the profile that says why is in the record; missing profiling tools are asked for, not worked around.
- [ ] The presets settled from the numbers and the pictures: tile sizes, 16 or 32-bit depth, cascade count.
- [ ] The design's targets, each marked met or missed. A miss is reported to the user with what it would take.
- [ ] `docs/guide/render-settings.md` and `renderer.md` say what each preset costs.

**Done:** Every target has a measured number beside it, and the misses are known to the user.
