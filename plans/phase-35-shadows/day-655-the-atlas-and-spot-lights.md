# Phase 35 / Day 655 — The Atlas and Spot Lights

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 654.

Many lights share one texture.

## Tasks

- [x] `ShadowAtlas` (CPU): a quadtree of power-of-two tiles; allocate, free, resize; the same requests give the same places every run.
- [x] The size a light asks for, from its radius on screen, with the quarter-step margin before it changes; when full, sizes are halved from the least important up, then lights are left out, counted and logged once.
- [x] The atlas texture: owned by the pass, kept between frames, remade on a reset or a change of preset with every tile marked as undrawn.
- [x] Spot lights: a tile each, drawn every frame for now; `point_light.frag` and its multisampled form compare inside the cone.
- [x] Tests of the allocator: random requests never overlap and never leak; a light on a size boundary keeps its tile; 200 lights in a small atlas degrade in the documented order.
- [x] GPU tests: a box under a spot light against a ray test; two lights with neighbouring tiles do not bleed into each other; the reset rig.

**Done:** Spot lights cast, and a full atlas degrades in a fixed, counted order.

## Notes

- `ShadowAtlasTiles` (the quadtree) and `ShadowAtlasPlan` (sizes, degradation, kept places) are in `renderer/shadow_atlas.h` with no device; `ShadowAtlasMap` owns the texture. A tile is not resized in place: a light whose size changed frees it and takes another.
- "Marked as undrawn" is `ShadowAtlasPlan::Reset` for now: every tile is drawn every frame, so there is no drawn mark until Day 657 keeps tiles.
- A light's view has a normal offset that grows with the distance (`ShadowViewData::range.w`); the sun's stays fixed (`range.z`). Nothing behind a light or beside its picture is shadowed.
- Wide cones are coarse: at a half-angle of 77 degrees and 256 texels a texel is about 0.25 m at the test's box, and the shadow's edge moves by that much. The GPU test's margin says so (0.1 m narrow, 0.35 m wide).
- The layer that shows the sun's shadows draws no spot lights' tiles.
- Mixed lights (a sun and spot lights) are covered by the renderer demos and Day 661, not by a ray test.

## Post-implementation code review

`/code-review high`, 6 findings, all fixed:

1. Lights past the frame's 256 views made others smaller first, and `atlas_halved` counted lights with no tile: `Plan` takes the view budget (test).
2. An atlas with no room was asked for, and logged, every frame, with nothing counted as dropped: the failure is remembered (test) and the lights are counted.
3. Shadows were turned on by the sun's pass alone, so a failed atlas pass would abort: both passes must be valid. No test: the null device cannot fail one pass's shaders.
4. Quadratic lookups in `Plan` and `FrameResources::WriteLights` with many spot lights: binary searches over sorted lists.
5. The sun's debug layer planned and culled spot views it never drew (test).
6. A comment said the held tiles were ordered by light when they were not: they are now.

## Runs

On Linux, final code:

- `--affected` plain: `ran 5710 of 5913 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded)`: 5550 passed, 157 skipped, 3 failed: the minted DXIL and Metal modules (expected until Days 664 and 665) and `engine_c_scene` (known flaky; passed alone).
- `--affected` asan: `ran 4868 of 5044 tests (... flavors: asan ...)`: 4806 passed, 60 skipped, 2 failed: the DXIL and Metal modules.
- `-L docs`: `ran 13 of 5913 tests`, all passed. Gates: `ran 198 of 5913`, 193 passed, 5 skipped.
- Clang unity and GCC `--unity=off` builds clean; the `[shadows]` renderer and Vulkan GPU tests pass with `ENGINE_RHI_REQUIRE_GPU=1`.
- tsan not run: the day adds no concurrency.
