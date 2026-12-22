# Phase 33 / Day 617 — Temporal Tuning and the Default

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 616.

Tune, then turn it on for everyone and keep the existing picture tests as they are.

## Tasks

- [ ] Ghosting test: a bright square crossing black; 4 frames after it leaves a pixel, that pixel is within 8 of black.
- [ ] Look at `model_viewer` (skinned), `render_features_demo`, `particles_demo` and `renderer_demo` moving; record what was tuned and why.
- [ ] Set `renderer.antialiasing` default to `taa`.
- [ ] Every existing image, golden and hash test sets `renderer.antialiasing=off` explicitly (command line or settings), never through a test-only default; `grep` the screenshot tests and list them in the day file. No committed reference image changes.
- [ ] Single-frame `--screenshot` paths draw a documented number of frames or accept an aliased first frame; decide and test.
- [ ] Reference images for `taa` on Vulkan.

**Done:** The default is temporal, the whole Vulkan suite of pictures passes unchanged, and the new references are committed.

## Post-implementation code review

(To be filled in when the day is done.)
