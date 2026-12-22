# Phase 33 / Day 617 — Temporal Tuning and the Default

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 616.

Tune, then turn it on for everyone and keep the existing picture tests as they are.

## Tasks

- [x] Ghosting test: a bright square crossing black; 4 frames after it leaves a pixel, that pixel is within 8 of black.
- [x] Look at `model_viewer` (skinned), `render_features_demo`, `particles_demo` and `renderer_demo` moving; record what was tuned and why.
- [x] Set `renderer.antialiasing` default to `taa`.
- [x] Every existing image, golden and hash test sets `renderer.antialiasing=off` explicitly (command line or settings), never through a test-only default; `grep` the screenshot tests and list them in the day file. No committed reference image changes.
- [x] Single-frame `--screenshot` paths draw a documented number of frames or accept an aliased first frame; decide and test.
- [x] Reference images for `taa` on Vulkan.

**Done:** The default is temporal, the whole Vulkan suite of pictures passes unchanged, and the new references are committed.

## Post-implementation code review

Built 2026-12-22.

**Looking at it.** `renderer_demo`, `render_features_demo`, `particles_demo` and `model_viewer` (the skinned robot) were drawn with `off` and `taa` and compared by eye: edges are smoothed, rain, sparks, trail and smoke survive, no trails were seen, and the overlay text is untouched. Nothing was retuned: a tenth of the new frame, up to eight tenths under the reactive mask.

**Single frames.** The first frame of a history is drawn without the offset, so one picture on its own is byte for byte the picture of `off`; a test or a screenshot of one frame needs nothing.

**Picture tests set to `off`:** `render_features_demo_screenshot`, `particles_demo_screenshot_gpu` and `_cpu` (`--set`), and the C hosts that read pixels after several frames: `host_scene`, `host_script_scene`, `host_instances`, `host_terrain`, `host_particles`, `host_import`, `host_glass_screen`, `host_offscreen`, `walk_around` (`plain_pictures.h`). The other `--screenshot` tests compare no pixels (`model_viewer`, `navigation_demo`, `physics_demo`, `script_demo`, `ui_demo`, `rhi_demo`, `renderer_demo`). For the C hosts to have a way, the C API's engine now declares `renderer.antialiasing`, and a surface's scene reads it.

**References:** `game/particles_demo/reference/night_taa.ppm` and `night_smaa.ppm` (tests `particles_demo_screenshot_taa` and `_smaa`; the second is the reference deferred from the SMAA day).

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620.

**Code review of Days 615 and 616 (high):** eight findings, all fixed here: shared skin palettes were written once per material slot among the previous ones; a remade offscreen texture started a new history each time (`FrameTarget::view`, at most 8 views); history images stayed after the filter was turned off; particles tested against the jittered depth without the offset; a view could be released while still drawn (600 renders); the filter could drop out without a message; an abandoned frame left an unwritten history marked valid; a failed masked mesh pipeline hid the mesh.

**Code review (high, commit cc9b5774):** six findings, all fixed with Day 618 (two tests that the new default would have failed, the surfaces' 48 MiB palette, history images made and destroyed each frame without motion, the compose hook's history, the stale doc comment, a pointer into the view history).
