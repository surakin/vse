# Phase 35 / Day 654 — Instances, Trees and Terrain

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 653.

The big sets, through the culls that exist.

## Tasks

- [x] Instance sets: `CullInstances` with each view's frustum and **the camera's** position for the distance limits; an instanced permutation; the instances' buffer room is shared after the visible ones are written, and what does not fit is counted.
- [x] Trees: the camera's level of detail is read and not changed by the shadow views.
- [x] Terrain: tiles chosen from the camera's position and culled by the view's frustum, so both draws use one level where they overlap; a depth-only terrain pipeline.
- [x] No path walks every instance: the test counts the chunks looked at.
- [x] Tests: a forest's shadows on terrain; a hill shadows the valley behind it; a flat terrain has no acne at the level boundaries; the picture is the same at 1 and 16 threads.
- [x] `render_features_bench`: the cost of the shadow views for its million instances.

**Done:** `render_features_demo` draws with shadows from its trees and its terrain.

## What was built

- `ShadowCasters::Gather` culls every instanced set (by chunk) and tree (by subtree) once per view and appends the visible instances to the frame's instance buffer after the G-buffer's; `InstancesInView` lists a view's draws. `renderer/instance_write.*` holds what the G-buffer pass and the casters share: the frustum and camera in a set's space, the room rule and the composed records.
- The distance and size limits and the levels of detail are the camera's. `TreeCullParams::keep_lod_state` reads a level state without writing it.
- `shadow.vert` has an `INSTANCED` permutation (and `ALPHA_TEST INSTANCED`, so instances with holes cast their shape); `ShadowPass` draws one instanced draw for each set or tree run and view.
- Terrain: `shadow_terrain.vert` is `terrain.vert` compiled depth-only (`ENGINE_SHADOW`), so both morph alike; the committed SPIR-V of the other terrain shaders is byte for byte unchanged. `TerrainPass::AddShadow`/`RecordShadow` draw each view's tiles, chosen from the camera's place and culled by the view's frustum.
- Without depth clamp the sun's views reach back over instanced sets and terrains too (their chunks' and roots' boxes).

## Verification

- `tests/rhi/shadow_instances_gpu_test.cpp` (Vulkan): the shadow map equals the G-buffer drawn from the light, texel for texel, for sets and trees with and without holes and for terrain over several levels; instances cast on terrain the shadows the same boxes cast; a ridge shadows the ground behind it; flat ground at a 15 degree sun has no acne; the picture is the same on 1 and 16 threads.
- `tests/renderer/shadow_casters_test.cpp`: one chunk box per view and chunk is tested, never one per instance; hidden and non-casting sets, the camera's distance limit and a full instance buffer. `instance_tree_cull_test.cpp`: a second view leaves the level state.
- `render_features_demo --screenshot --set renderer.shadows=medium` (looked at): trees and crates cast onto the terrain, no acne.
- `render_features_bench --scene cull` (Release, 1,000,000 instances): the four views' culls take 0.52 ms on one thread and 0.12 ms on 8 at 80 m (2,336 instances), 2.9 and 0.38 ms (1 and 16 threads) at 1000 m (502,754 instances).

## Test runs

- Affected, plain: `ran 874 of 5901 tests (phases: 3 4 5 6 28 35; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, all passed.
- asan: `ran 788 of 5032 tests`, all passed. tsan: `ran 462 of 4565 tests`, 461 passed, 1 skipped.
- Gates: `ran 198 of 5901 tests`, 193 passed, 5 skipped. Docs: `ran 13 of 5901 tests`, all passed.
- Builds: Clang (unity) and GCC (`--unity=off`) clean.

## Post-implementation code review

`/code-review high`, 9 findings.

- Fixed: two `const GpuMesh*` members that `shared_unit_check` refuses (the draws now name the scene's slot; the scoped runs do not include that gate); an instance cull that ignored the mesh's centre, in the G-buffer pass too (older than this day; a test fails without the fix); terrain shadow tiles dropped in silence (now the nearest are kept, counted in `SceneShadowStats` and logged); a terrain the camera's pass refuses still casting; one set of terrain shadow pipelines per pass object, rebuilt when two settings shared it; `Aborts:` lines on the instance writers; `TreeLodOf` returning the levels of an earlier frame.
- Documented: `refused` and `blended` count instanced entries once per view.
- Declined: the camera and a shadow view choosing different terrain levels. `terrain tiles: culling by a frustum changes no tile's level` compares culled and unculled selections from 200 places on rough ground and finds no difference; the test stays.

