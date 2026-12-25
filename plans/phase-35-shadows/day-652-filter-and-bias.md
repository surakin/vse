# Phase 35 / Day 652 — Soft Edges and Bias

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 651.

Make the edge good and keep it still.

## Tasks

- [x] The three filters behind one function, `ShadowFilter(...)`: one bilinear comparison, a 3x3 tent, a 5x5 tent. Taps are clamped to the tile.
- [x] The receiver moved along its normal by a texel-sized amount; the slope bias per preset; surfaces that face away skip the test.
- [x] Test, no acne: a lit plane tilted from 0 to 85 degrees has no shadowed pixel, per preset and cascade.
- [x] Test, no gap: at the foot of a wall the lit strip is at most a stated width, per preset. Both tests hold with the same constants.
- [x] Test, stillness: the camera moves by fractions of a texel and turns, the origin moves; the pixels of a static shadow's edge stay within a bound (`off` for anti-aliasing).
- [x] A debug view: cascades tinted, and the map shown in a corner, behind the G-buffer debug setting.
- [x] Look at `renderer_demo` and `render_features_demo` in a window; write down what was tuned and why.

**Done:** Acne, gap and stillness bounds all pass together at every preset.

## What was built

- `shaders/shadow_common.slang` has `ShadowFilter`: width 1 is one bilinear comparison, 3 a tent of 3 texels in 4 comparisons, 5 a tent of 5 texels in 9. Each comparison is clamped to the tile. `renderer::ShadowFilter` is the CPU twin.
- The debug layer `shadows` (`GBufferLayer::Shadows`, `renderer::ShadowDebugView`, `renderer_demo --gbuffer shadows`): cascades in colors, the map in the lower left corner.
- Pages: `docs/guide/renderer.md` ("The sun's shadows", the reset table), the demo's `README.md`, `docs/reference/`.

## What was tuned, and why

Measured on the GPU (NVIDIA, Vulkan): the smallest normal offset with which no tilt up to 85 degrees darkens a plane, and the lit strip at the foot of a thin wall with the sun at 20, 45 and 70 degrees.

| Slope bias | Offset needed, low / medium / high (texels) | Widest strip (texels) |
|---|---|---|
| 0 | 1.3 / 2.1 / 3.0 | 0.25 |
| 0.5 | 1.0 / 1.7 / 2.6 | 0.6 |
| **1.0** | **0.6 / 1.4 / 2.3** | **1.05** |
| 1.5 | 0.3 / 1.0 / 1.9 | 1.45 |
| 2.0 | 0.1 / 0.7 / 1.6 | 1.8 |

- **The size of the 16-bit step does not matter for the sun.** A step is about 1/32 texel at 2048 texels a tile and 1/64 at 1024, so one step or two (NVIDIA's Vulkan driver counts the constant bias in double steps) needed the same offsets. `depth_bias` stays 1. This holds where the device has depth clamp; without it a view reaches back to the casters and its steps grow. That case was not measured.
- **Slope bias 1 in every preset:** less needs offsets that shift the shadow more, more opens the strip.
- **Offsets 1.0 / 2.0 / 3.0:** `low` came down from 1.5, which was more than it needed. What is left over the need is margin for normal maps.
- The tests fix the strip at 1.25 texels for every preset.
- **Both demos, looked at** in pictures drawn offscreen at every quality, and run in a window for 120 frames at `high` without a warning. No acne and no gaps were seen. In `render_features_demo` the trees and the terrain cast nothing yet (Day 654). `renderer_demo` at 640 x 360, `high`: 0.17 ms for the map and 0.47 ms for the lighting pass.

## Verification

- `tests/rhi/shadow_bias_gpu_test.cpp`: acne and strip at the map, for single and double steps; acne through the frame in every cascade; stillness under camera moves, a quarter turn and a new origin (at most 3 of 255 levels); the debug layer, also over a device reset. The CPU twin and the shader agree for all three filters (`tests/rhi/lighting_gpu_test.cpp`).
- 20 faults planted in the constants, the filter, the snapping and the debug view: all caught. One survived at first (the debug view's light direction) and got a check.
- `ran 2393 of 15457 tests (phases: 3 4 5 6 12 29 35; flavors: all; ...)`: 2391 passed, 2 skipped. Docs `ran 13 of 5884`, all passed. GCC non-unity builds clean; `docgen lint` at zero. The debug layer's reset test was added after that run and has run in plain and asan.
- Not run: Direct3D 12 and Metal (no shaders minted there until Days 664 and 665).

## Post-implementation code review

`/code-review high` on the day's diff: no important findings.
