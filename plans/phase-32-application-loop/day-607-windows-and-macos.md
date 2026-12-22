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

## Post-implementation code review

The Mac's change is a test split (build.conf, phases.txt); no engine code changed, so no `/code-review` run.
