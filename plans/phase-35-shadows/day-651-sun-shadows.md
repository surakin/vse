# Phase 35 / Day 651 — Shadows from the Sun

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 650.

The first picture with a shadow in it.

## Tasks

- [ ] The sun's map: a transient depth texture for the rendered view, one tile per cascade.
- [ ] `LightData` grows to 64 bytes (first shadow view, view count) in the C++ and in every shader that declares it, in one commit; the shadow view buffer; the new bindings of the lighting set, with 1 x 1 stand-ins when shadows are off.
- [ ] `SceneFrame` gathers the casters (`ShadowCasters`, Day 649) after the G-buffer's `Prepare`, and gives its `FrameResources` room for them when shadows are on and none when they are off: as many records as objects, and joint matrices up to what `kMaxJointMatrices` leaves. The memory is measured.
- [ ] The maps are declared `DepthTexture2D` in the shaders (spike 3): a plain `Texture2D` gives a pointer cast on Metal.
- [ ] `shaders/shadow_common.slang`: pick the cascade, project, compare once, blend neighbours, fade the last. `lighting.frag` and its multisampled form use it for directional lights.
- [ ] The CPU twin in `renderer/lighting.*`, compared with the GPU's result.
- [ ] `shadows` and `shadow_distance` lose `mechanism_only`, and their texts the words that nothing draws them (`render_settings.*`, `shared_settings.cpp`, the guide, the three `listsettings.golden` files).
- [ ] Only the first casting directional light has a map; the others are counted and logged once.
- [ ] Tests: a box over a floor, the sun at three heights: lit and shadowed pixels agree with a ray against the box; two viewports with different cameras each have their own map; with `off` every existing reference is byte for byte the same.

**Done:** The sun casts shadows from rigid meshes under every anti-aliasing method on Vulkan.
