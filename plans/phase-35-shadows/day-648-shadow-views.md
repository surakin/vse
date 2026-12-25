# Phase 35 / Day 648 — Shadow Views

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 647.

Which volumes to draw and where they look. Pure functions in `renderer/shadow_views.*`, no GPU.

## Tasks

- [x] Cascade splits (logarithmic and even, blended) from the camera's near plane to the shadow distance.
- [x] A cascade's view: the bounding sphere of its part of the frustum, the light's orthographic matrix, the origin snapped to whole texels in world space from the double-precision render origin.
- [x] A spot light's view from its place, axis, radius and outer cone; a cone near 180 degrees is limited and documented.
- [x] A point light's six views, 90 degrees plus the filter's margin; `ShadowFaceOf(direction)`, the twin of the shader's.
- [x] A `Frustum` for each view, usable by every existing cull. The sun's has no near side, so a caster above the cascade is found; without `DeviceCaps::depth_clamp` the matrix reaches back to the casters' bounds instead.
- [x] Tests: each cascade holds the corners of its part of the view; a camera that turns does not change a cascade's size; a camera or origin moved by any amount moves the texel grid by whole texels (large worlds, 100 km out, included); every direction falls inside the face chosen for it; a light straight up, straight down and along each axis.

**Done:** The views are right and stable by test, without a device.

## Record (2026-12-25, Linux)

- `engine/renderer/shadow_views.*`. Every function takes a light's direction as `Light::direction` has it: from the surface toward the light.
- A cascade also covers the last tenth of the one before it (`ShadowCascade::blend_distance`), which Day 651's blending needs.
- The border around a tile (`ShadowBorder`) is half the filter, one texel for the bilinear weights and the normal offset: 3, 4 and 6 texels on low, medium and high.
- The near distance of a lamp is 5 cm, a hundredth of the radius for a light smaller than 5 m, and a ten-thousandth for one larger than 500 m.
- Tests: 15 cases in `tests/renderer/shadow_views_test.cpp`. 16 faults planted one at a time in a copy of the source (no snapping, a closed near side, a mirrored view, a spot light looking backwards, ...) are each caught.
- Affected tests, plain: `ran 697 of 5844 tests (phases: 3 4 5 6 35; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 90 s`, all passed. `--all -L docs` 13 of 13. The shadow tests pass under asan. GCC with `--unity=off` builds clean.
- Pages touched: `docs/guide/renderer.md` ("Shadow views"), `docs/reference/`.

## Post-implementation code review

`/code-review high` on the day's diff: 3 important findings, all fixed with a regression test that fails without the fix.

1. A spot light's view looked away from its cone, because `Light::direction` was read as the way the light travels; the sun's functions asked for the same opposite. The test had the same misreading.
2. Lights the scene accepts stopped the program: a very large radius, a cone close to zero, a directional light without a direction.
3. A shadow distance just past the camera's near plane stopped the program.
