# Phase 33 / Day 613 — SMAA Passes

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 612.

Three fullscreen passes on the tone-mapped image, before the scale to the window.

## Tasks

- [x] `shaders/smaa_edges.frag.slang` (luma, threshold 0.1), `smaa_weights.frag.slang` (16 search steps, no diagonal or corner features unless the spec says otherwise), `smaa_blend.frag.slang`.
- [x] `engine/renderer/smaa_pass.{h,cpp}`: a `Recreatable` owner of the pipelines and the two table textures (CPU source: the include file), with the graph passes `smaa_edges`, `smaa_weights`, `smaa_blend`.
- [x] `SceneFrame` adds them when `antialiasing` resolves to `smaa`.
- [x] Tests: an image test of thin slanted bright lines on black counts hard steps (neighbour difference above 200) and finds at most half as many as `off`; a flat picture is unchanged byte for byte; switch `off`/`smaa` 10 times and reset the device with resource counts unchanged.
- [ ] A reference image (Vulkan) and the guide's paragraph.

**Done:** `smaa` smooths edges on Vulkan, survives a switch and a reset, and leaves text untouched.

## Post-implementation code review

**Implemented (2026-12-22, Linux).** `renderer_demo` with `smaa`, RTX 3060, validation and synchronization validation clean: the floor's far silhouette, a staircase without it, has smooth ramps; luma steps above 150 between neighbours drop from 9900 to 6882. The reference image is recorded with the closing test run.

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. **Code review (high, commit cef872cc):** three findings, all fixed with Day 614: the smaa switch-and-reset test used a frame without a `DeviceHost`, which `antialiasing` (a pipeline rebuild) is refused without (it has one now); the pass decided to filter before its blend pipeline existed and dropped the filter silently (`SmaaPass::Prepare`, `Valid` checks the blend layout, a warning once); the reference image's task was ticked though only the paragraph exists (unticked).
