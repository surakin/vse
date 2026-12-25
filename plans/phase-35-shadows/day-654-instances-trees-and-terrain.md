# Phase 35 / Day 654 — Instances, Trees and Terrain

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 653.

The big sets, through the culls that exist.

## Tasks

- [ ] Instance sets: `CullInstances` with each view's frustum and **the camera's** position for the distance limits; an instanced permutation; the instances' buffer room is shared after the visible ones are written, and what does not fit is counted.
- [ ] Trees: the camera's level of detail is read and not changed by the shadow views.
- [ ] Terrain: tiles chosen from the camera's position and culled by the view's frustum, so both draws use one level where they overlap; a depth-only terrain pipeline.
- [ ] No path walks every instance: the test counts the chunks looked at.
- [ ] Tests: a forest's shadows on terrain; a hill shadows the valley behind it; a flat terrain has no acne at the level boundaries; the picture is the same at 1 and 16 threads.
- [ ] `render_features_bench`: the cost of the shadow views for its million instances.

**Done:** `render_features_demo` draws with shadows from its trees and its terrain.
