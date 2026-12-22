# Phase 33 / Day 611 — The Settings and the Render Scale

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 610.

`render_scale` is declared and read by nothing; this day makes it real and declares the method setting. The default method is `off` until Day 617.

## Tasks

- [x] `engine/renderer/antialiasing.h`: `enum class AntiAliasing : u8 { Off, Smaa, Taa, Msaa2x, Msaa4x, Msaa8x }`, `u32 SamplesOf(AntiAliasing)` (1, 1, 1, 2, 4, 8), `u32 ScaledExtent(u32 window, f32 scale)` (rounded, at least 1, at most the device's `max_texture_dimension_2d`).
- [x] Register the render setting `antialiasing` (values `off`, `smaa`, `taa`, `msaa2x`, `msaa4x`, `msaa8x`; default `off`; cost `PipelineRebuild`) with its `renderer.antialiasing` key and description; drop `mechanism_only` from `render_scale`.
- [x] `ResolveAntiAliasing(requested, device caps)`: what will run. Until its day a method resolves to `off`; each day removes its own line. The fallback is logged once per change.
- [x] `SceneFrame` draws the scene at `ScaledExtent` of the output; the camera's viewport and the frame data use the scaled size. Overlay, labels and UI stay at the output size.
- [x] `shaders/scale.frag.slang` and a scale pass after tone mapping: above 1 a tent filter that covers every source texel, below 1 bilinear, in linear light. At 1 the pass is not added.
- [x] `compose_.scene_target`, the viewport widget and `UiSurfaceTarget` paths get the same scale or are documented as unscaled; decide per path and test the chosen behaviour.
- [x] Tests: `ScaledExtent(1920, 0.25) == 480`, `(1, 0.25) == 1`, `(1280, 2) == 2560`; transient textures have the scaled size at 0.5, 1 and 2 (null device); a change at run time keeps resource counts after a reset (`reset_rig.h`); a one-pixel checkerboard at scale 2 reads back grey (within 8 of 188 sRGB), at scale 1 black and white.
- [x] Update the demos' `listsettings` goldens, `docs/guide/render-settings.md` and `renderer.md`.

**Done:** Scales 0.25 to 2 work at run time on Vulkan; at scale 1 and `off` every existing image test is byte for byte as before.

## Post-implementation code review

**Implemented (2026-12-22, Linux).** Every path scales the same way, the compose hook's target included (the scene is drawn at the scaled size of whatever target it is given); text, labels and UI stay at the output size. The debug view of the G-buffer goes through the scale pass too. `scale.frag` is SPIR-V only until the Windows and macOS days.

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. **Code review (high, commit 531652ea):** 7 findings, fixed with Day 612. (1) `ScalePass` took its source's size from the graph, which an import has none of: the size is passed in. (2) `ui_demo_gpu_test` relied on `render_scale` changing nothing: it uses `gpu_timings`. (3) reset and run-time change tests of the scale pass added. (4) an ignored `render_scale` is logged once and documented. (5) dead code in the D3D12 caps removed. (6) the guide's settings count and list corrected. (7) the fallback warning names the method.
