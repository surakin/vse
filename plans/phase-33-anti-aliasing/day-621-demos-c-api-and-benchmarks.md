# Phase 33 / Day 621 — Demos, the C API and Benchmarks

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Days 613, 617 and 620.

Programs get the setting with no code of their own.

## Tasks

- [x] Run every rendering demo under the six methods; fix what needs a demo change in the engine instead.
- [x] Demos that move their camera by a jump call `CutHistory`.
- [x] The C API's surfaces follow `renderer.antialiasing` and `render_scale`; a history per surface; a test through `engine_get_api` switching methods on an off-screen surface.
- [x] `renderer_bench` (or `antialiasing_bench`): GPU time of each pass (`Renderer::PassTimings`, Day 610) and target memory of each method at 1920x1080, on a `soak` or `bench` label; the table goes in `docs/guide/renderer.md`.
- [x] Tests: a `demo` test per method on one demo with validation on.

**Done:** All six methods run in the demos and through the C API, and the costs are measured.

## Post-implementation code review

Built 2026-12-22. 48 runs (renderer_demo, render_features_demo, particles_demo, model_viewer, script_demo, physics_demo, navigation_demo, ui_demo under the six methods, with validation and synchronization validation): no messages, and the pictures were looked at; no demo needed a change to draw. model_viewer's frame key and renderer_demo's orbit/fly switch call CutHistory. The C API read the settings only at creation, and a surface's renderer could not apply an anti-aliasing change (a pipeline rebuild needs a DeviceHost): new `Renderer::TakeSceneSettings` and `SceneFrame::FollowSettings` take the method and the scale without a rebuild, and surfaces call it each frame; `render_scale` is now a setting of the engine library. `host_offscreen` switches all methods and scales on a live surface. The demo tests per method are particles_demo's (off, smaa, taa, msaa4x against reference pictures, msaa2x and msaa8x for validation only). The benchmark test is labelled soak and exists only in an optimized tree (the table in docs/guide/renderer.md is from a run by hand).

Tests (Linux): `--affected` `ran 1592 of 5699 tests (phases: 3 4 5 6 22 23 31 33; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, 1557 passed, 35 skipped, none failed; `--all -L docs` 13 of 13; the engine-library, particles_demo, renderer_demo and model_viewer tests also by name in every flavor. Code review: high effort, six findings, all fixed.

- The benchmark printed pass names from the destroyed renderer (a use after free): the names are copied into the run. The sanitizer flavors do not build this program, so ASan has not run over it.
- The benchmark test failed where there is no device: the section exits 77 there and the test has `skip_return_code=77`.
- A row could report a lower sample count under the requested name: such a row now says what the device draws.
- `host_offscreen`'s render scale loop passed with the scale ignored: it now compares each picture with the one at scale 1, and was seen to fail with the scale not taken.
- The engine library guide's paragraph on the two settings was rewritten.
- The benchmark test had not run as a test: run in a release tree (1 passed); `--affected --soak` 1557 passed, 35 skipped, none failed (`ran 1592 of 5699 tests`).
