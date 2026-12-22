# Phase 32 / Day 605 — Port the Rendering Demos

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 604.

The demos that are mostly drawing, among them one that uses the RHI directly and has no `Renderer`.

## Tasks

- [ ] `renderer_demo`: window and offscreen, the orbit and fly cameras, the reset and crash tests.
- [ ] `render_features_demo`: window, `--screenshot`, `--headless`.
- [ ] `model_viewer`: orbit, zoom, clip pause and next (drawing goes on while the animation is paused), `--screenshot`.
- [ ] `ui_demo`: the UI gets input once per frame and not once per tick; the viewport widget; resize; `--screenshot` and its script words.
- [ ] `rhi_demo`: `Application` with a device and swapchain and no `Renderer`; add that mode if Day 603 did not.
- [ ] Each keeps its command-line options, its screenshot and hash tests pass, and a changed image, hash or output is explained, not re-recorded silently.

**Done:** The five demos derive from `Application`, have no frame loop of their own, and their tests pass.

## Post-implementation code review

(To be filled in when the day is done.)
