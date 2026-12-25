# Phase 35 / Day 648 — Shadow Views

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 647.

Which volumes to draw and where they look. Pure functions in `renderer/shadow_views.*`, no GPU.

## Tasks

- [ ] Cascade splits (logarithmic and even, blended) from the camera's near plane to the shadow distance.
- [ ] A cascade's view: the bounding sphere of its part of the frustum, the light's orthographic matrix, the origin snapped to whole texels in world space from the double-precision render origin.
- [ ] A spot light's view from its place, axis, radius and outer cone; a cone near 180 degrees is limited and documented.
- [ ] A point light's six views, 90 degrees plus the filter's margin; `ShadowFaceOf(direction)`, the twin of the shader's.
- [ ] A `Frustum` for each view, usable by every existing cull. The sun's has no near side, so a caster above the cascade is found; without `DeviceCaps::depth_clamp` the matrix reaches back to the casters' bounds instead.
- [ ] Tests: each cascade holds the corners of its part of the view; a camera that turns does not change a cascade's size; a camera or origin moved by any amount moves the texel grid by whole texels (large worlds, 100 km out, included); every direction falls inside the face chosen for it; a light straight up, straight down and along each axis.

**Done:** The views are right and stable by test, without a device.
