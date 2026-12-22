# Phase 32 / Day 605 — Port the Rendering Demos

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 604.

The demos that are mostly drawing, among them one that uses the RHI directly and has no `Renderer`.

## Tasks

- [x] `renderer_demo`: window and offscreen, the orbit and fly cameras, the reset and crash tests.
- [x] `render_features_demo`: window, `--screenshot`, `--headless`.
- [x] `model_viewer`: orbit, zoom, clip pause and next (drawing goes on while the animation is paused), `--screenshot`.
- [x] `ui_demo`: the UI gets input once per frame and not once per tick; the viewport widget; resize; `--screenshot` and its script words.
- [x] `rhi_demo`: `Application` with a device and swapchain and no `Renderer`; add that mode if Day 603 did not.
- [x] Each keeps its command-line options, its screenshot and hash tests pass, and a changed image, hash or output is explained, not re-recorded silently.

**Done:** The five demos derive from `Application`, have no frame loop of their own, and their tests pass.

## Post-implementation code review

**What changed beyond the ports (2026-12-22, Linux):** `Application` gained `OnCommandOnly`, `OnDeviceSetup`, `OnResetBegin`, `OnResetEnd`, `SetWindowTitle`, `DrawAt`, `ApplicationDesc::screenshot_format` and `headless_option`; `Graphics` gained
`ResizeTarget` and a target format; `ui::WindowAdapter` gained `Post`. Screenshots compared with the old programs were pixel-identical (all five; the `render_features_demo` headless hash too). The `--help` and `--list-settings` goldens of the demos gained the application's
options and settings (`--tick-rate`, `app.*`).

**High-effort review:** 8 findings.

1. Fixed: `model_viewer FILE --headless` crashed (no frame); it is an unknown option again (test `model_viewer_headless`).
2. Fixed: a GPU lost in a `ui_demo` screenshot run exited 1, not 3.
3. Fixed: the demos pinned their worker threads (the old ones did not, or had no scheduler).
4. Declined: `model_viewer` and `render_features_demo` stand still while the system holds the thread in a window resize: `Application` only draws there, by design (Day 603). In `KNOWN-ISSUES.md`.
5. Fixed: scripts of `renderer_demo` and `ui_demo` stalled while the window was minimized.
6. Fixed: `--help` listed `--headless` in programs that refuse it, and `--frames` twice.
7. Fixed: `RENDERER_DEMO_FRAMES` took a negative value and overrode `--frames 0`.
8. Fixed: `--frames N` could draw more than N pictures (test `renderer_demo_frames_exact`, seen to fail without the fix); `model_viewer` and `render_features_demo` keep drawing from a resize past the count, which changes nothing they report.

`scripts/test-phase.sh --affected --flavor all`: `ran 4651 of 14647 tests (phases: 3 4 5 6 15 22 28 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, all passed (5 skipped). The demos' own tests with display and crash tests included passed in plain and,
for the five, asan. `-L docs` (13 tests), the GCC non-unity build, the module dependency gate and the format check passed. Nothing was built on Windows or macOS.
