# Phase 33 / Day 621 — Demos, the C API and Benchmarks

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Days 613, 617 and 620.

Programs get the setting with no code of their own.

## Tasks

- [ ] Run every rendering demo under the six methods; fix what needs a demo change in the engine instead.
- [ ] Demos that move their camera by a jump call `CutHistory`.
- [ ] The C API's surfaces follow `renderer.antialiasing` and `render_scale`; a history per surface; a test through `engine_get_api` switching methods on an off-screen surface.
- [ ] `renderer_bench` (or `antialiasing_bench`): GPU time of each pass (`Renderer::PassTimings`, Day 610) and target memory of each method at 1920x1080, on a `soak` or `bench` label; the table goes in `docs/guide/renderer.md`.
- [ ] Tests: a `demo` test per method on one demo with validation on.

**Done:** All six methods run in the demos and through the C API, and the costs are measured.

## Post-implementation code review

(To be filled in when the day is done.)
