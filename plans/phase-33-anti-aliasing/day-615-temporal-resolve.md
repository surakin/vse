# Phase 33 / Day 615 — The Temporal Resolve

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Days 613 and 614.

Jitter, reproject, clamp, blend. History belongs to a view.

## Tasks

- [ ] Jitter: `Vec2 TemporalJitter(u32 index)`, Halton (2, 3), 8 offsets in [-0.5, 0.5] pixels, `index` counted from the last history reset; applied to the projection only, never to motion or culling.
- [ ] `engine/renderer/view_history.{h,cpp}`: a view's history image, previous matrices and jitter index, `Recreatable`; `SceneFrame` keys one per output target, so two viewports do not share. A history unused for 60 frames is released.
- [ ] `shaders/taa_resolve.frag.slang` and `temporal_pass`: reproject by motion, clamp to the 3x3 neighbourhood (YCoCg), blend 0.1 of the new frame, more where the history is off screen or the mask says so; input and output sizes are separate parameters (equal today). Runs on the HDR image before tone mapping.
- [ ] Resets: first frame, resize, scale or method change, device reset, and a camera cut: `SceneFrame::CutHistory()` (called by a program that teleports its camera).
- [ ] Tests: jitter values repeat with period 8 and average within 0.07 pixel of 0; a still scene after 16 frames has at most half the hard steps of `off`; after `CutHistory` the next frame equals a fresh start byte for byte; two views give the same pictures as each alone; reset and switch keep resource counts.

**Done:** `taa` works for still and moving scenes on Vulkan.

## Post-implementation code review

(To be filled in when the day is done.)
