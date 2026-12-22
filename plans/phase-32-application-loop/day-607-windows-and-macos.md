# Phase 32 / Day 607 — Windows and macOS (the user's machines)

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 606.

The window events differ most per platform: modal resize on Windows, the Cocoa run loop on macOS.

## Tasks

- [x] Build with MSVC, clang-cl and both Apple architectures, unity on and off (the Mac: four trees, 0 failed; the PC: its own part).
- [x] (the Mac: resize, minimise, fullscreen and reset driven by a script; the live edge drag is not done, see `KNOWN-ISSUES.md`) Run the phase's tests on Direct3D 12, Vulkan and Metal; resize, minimise and a reset by hand on each.
- [x] (the Mac) Build and run every ported demo on both, in each mode it has (window, `--screenshot`, `--headless`).
- [x] (the Mac) Fix what differs; record the runs.

**Done:** The phase builds and passes on both, or what does not is in `KNOWN-ISSUES.md`.

## Results (the Mac, 2026-12-22)

All four trees (arm64 and x86-64, unity on and off) build with 0 failed. `--affected`: arm64 `ran 407 of 5374 tests (phases: 4 5 6 32; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 16 s`, x86-64 `ran 407 of 5373 tests (same) in 21 s`; 402 passed, 0 failed, 5 skipped on each. `-L demo`: 87 passed, 0 failed, 9 skipped of 96 on each. Found: `renderer_demo_frames_exact` failed on Metal (two upload frames, not one); fixed with a Metal test at frame 8 and `--rhi vulkan` on the old one. Every demo ran in a window with `--frames 30` and Metal validation, `--headless` where it has one, and `--screenshot`.

## Results (the PC, 2026-12-22, AMD Radeon 860M)

- **Builds:** MSVC and clang-cl, unity on and off, 0 failed. One fix: a `size_t` to `u32` conversion in `tests/app/application_graphics_test.cpp` (MSVC C4267).
- **Phase 32 tests:** MSVC plain + asan `ran 80 of 9960 tests (phases: 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`; clang-cl `ran 40 of 5300 tests`; all passed.
- **The demos' phases** (3, 4, 5, 6, 12, 25, 27, 29-32, `--all --no-display`): MSVC plain + asan `ran 3633 of 9960 tests`, 3630 passed, 1 failed, 2 skipped; clang-cl `ran 1881 of 5300`, 1879 passed, 1 failed, 1 skipped. The one failure was `renderer_demo_frames_exact`: Direct3D 12 opens one more frame while it sets up (the object index stream), so frame 7 was the fifth picture. `renderer_demo_frames_d3d12` (frame 8) covers it.
- **Every ported demo** on Direct3D 12 and Vulkan, in a window with validation on and with `--screenshot`: `particles_demo`, `physics_demo`, `navigation_demo`, `script_demo` (400 bodies), `renderer_demo`, `render_features_demo`, `model_viewer`, `rhi_demo`, `ui_demo`; all exit 0 with no validation message. Particles and navigation `--headless`, the spatial, storage and net demos, and `hello_window` and `input_probe` in a window exit 0.
- **Resize, minimise, restore, maximise, close** for those nine on both backends, plus resets (`renderer_demo` script, `--reset-every` in the particle and render-features demos): 24 runs, all exit 0, none hung, no validation message. Driven by window calls from a script, not by hand.
- **Not done:** an interactive drag resize (the modal loop), the `display` window tests, `script_demo --headless` at its default size.

## Post-implementation code review

The Mac's change is a test split (build.conf, phases.txt); no engine code changed, so no `/code-review` run.


The PC: `/code-review high` over its diff, one finding (an unused `macos_items` line in the new Windows-only test), fixed.
