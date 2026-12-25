# Phase 35 / Day 651 — Shadows from the Sun

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 650.

The first picture with a shadow in it.

## Tasks

- [x] The sun's map: a transient depth texture for the rendered view, one tile per cascade.
- [x] `LightData` grows to 64 bytes (first shadow view, view count) in the C++ and in every shader that declares it, in one commit; the shadow view buffer; the new bindings of the lighting set, with 1 x 1 stand-ins when shadows are off.
- [x] `SceneFrame` gathers the casters (`ShadowCasters`, Day 649) after the G-buffer's `Prepare`, and gives its `FrameResources` room for them when shadows are on and none when they are off: as many records as objects, and joint matrices up to what `kMaxJointMatrices` leaves. The memory is measured.
- [x] The maps are declared `DepthTexture2D` in the shaders (spike 3): a plain `Texture2D` gives a pointer cast on Metal.
- [x] `shaders/shadow_common.slang`: pick the cascade, project, compare once, blend neighbours, fade the last. `lighting.frag` and its multisampled form use it for directional lights.
- [x] The CPU twin in `renderer/lighting.*`, compared with the GPU's result.
- [x] `shadows` and `shadow_distance` lose `mechanism_only`, and their texts the words that nothing draws them (`render_settings.*`, `shared_settings.cpp`, the guide, the three `listsettings.golden` files).
- [x] Only the first casting directional light has a map; the others are counted and logged once.
- [x] Tests: a box over a floor, the sun at three heights: lit and shadowed pixels agree with a ray against the box; two viewports with different cameras each have their own map; with `off` every existing reference is byte for byte the same.

**Done:** The sun casts shadows from rigid meshes under every anti-aliasing method on Vulkan.

## Record (2026-12-25, Linux)

- `shaders/shadow_common.slang` (the cascade is picked, the point moved along its normal and compared once, neighbours mixed, the last faded), used by `lighting.frag` and its multisampled form. `LightData` is 64 bytes; `ShadowViewData` (112 bytes) and its buffer; bindings 8 to 10 of the lighting set, with a 1 x 1 map at depth 1 as the stand-in.
- `SceneFrame` draws the map as a transient texture in a pass named `sun_shadows` and counts what it did in `SceneFrame::Shadows()`. The G-buffer debug view has no shadows.
- **Backends without the shaders keep working from the old libraries**: `LightDataStride` gives 48 bytes there and the shadow bindings are left out. Their five lighting shaders are out of date until Days 664 and 665, so the two tests that compare minted modules fail on every machine until then (`KNOWN-ISSUES.md`).
- **Memory:** the map is 4 MB at `low` and 32 MB at `medium` and `high` (16-bit). The casters' room is 1.3 MB for 1024 objects and 48 MB of joint matrices with the default `joint_palette_bytes`; both are given back when shadows are switched off.
- Two gate failures that came in with Days 649 and 650 were found and fixed: `shadow_casters.*` and `shadow_pass.*` belong to `renderer_passes` (a cycle), and `tests/renderer/shadow_rig.h` held a pointer to a `MeshData`. The scoped runs of those days did not include the two gates.
- Tests: the sun's shadow of a box agrees with a ray at every compared pixel, at 25, 45 and 60 degrees, at every quality, and at 45 degrees under SMAA, TAA and MSAA 2x, 4x and 8x; two views have their own maps; shadows switched on and off at run time and over a reset give the same pictures and resource counts; the CPU twin matches the GPU. With `off` the existing pictures are unchanged. Of 33 faults planted in copies of the source 32 are caught; the other (the box of casters on a device without depth clamp) has no test in the frame, because every device here clamps.
- Affected tests, all three flavors in one run: `ran 14889 of 15444 tests (phases: all; flavors: all; display: included; crash tests: excluded; soak: excluded) in 677 s`: 14710 passed, 172 skipped, 7 failed. Six are the two minted-module tests above in each flavor; the seventh is a known flaky X11 clipboard test, which passed 3 of 3 alone. `--all -L docs` 13 of 13. GCC with `--unity=off` builds clean.
- Not run: Windows and macOS (Days 664, 665).
- Pages touched: `docs/guide/renderer.md` ("The sun's shadows", "The shadow depth pass"), `docs/guide/render-settings.md`, `docs/reference/`.

## Post-implementation code review

`/code-review high` on the day's diff: 1 important finding, fixed.

- When memory ran out as the casters' room was made, and the old buffers could not be made again either, no later frame tried again and every frame failed until a device reset. `FrameResources::SetCasterRoom` now makes missing buffers again and `SceneFrame` asks for them each frame. Two tests cover it; they needed a null device whose memory can run out and come back (`NullDeviceOptions::buffer_limit`).
