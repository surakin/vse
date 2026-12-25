# Phase 35 / Day 649 — Casters the Camera Does Not See

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 648.

The G-buffer writes records for visible objects only. Shadows need the others too.

## Tasks

- [x] `ShadowCasters::Gather(scene, views)`: for each view the casting objects in its frustum (through the scene's hierarchy), and one list of all of them, each once, in slot order.
- [x] Left out: hidden and no-shadow objects, blended materials, meshes that are missing or not ready. Counted, never fatal.
- [x] Records and joint palettes for casters the G-buffer did not write. `FrameResources` gets room for them of its own, so shadows never take a visible object's place; a full buffer drops casters, counted.
- [x] Morph jobs are shared with the G-buffer's; a caster out of view gets its own job.
- [x] Direct3D 12's object index stream has 65,536 entries: the limit is checked and counted here too.
- [x] Tests on the null device: an object behind the camera and in front of the sun is a caster; an object seen by the camera and by four views has one record; a scene with twice the room drops casters and no visible object; a skinned caster out of view has its palette.
- [x] A benchmark line: gathering for 4 and for 90 views over 1,000 and 10,000 objects.

**Done:** Every caster has the data to be drawn, whatever the camera sees.

## Record (2026-12-25, Linux)

- `engine/renderer/shadow_casters.*` (`ShadowCasters`). `FrameResources` has room for casters after its other records and joint matrices, by two constructor arguments that are 0 by default; `GBufferPass::DrawnAt` and `RequestMorph`, `MaterialSystem::IsBlended`, and flags for `RenderScene::Cull` to leave out. The G-buffer's morph code moved to a function of its own, unchanged.
- **The Direct3D 12 limit is not 65,536 here.** That is the most objects one pass draws; the object index stream itself has 262,144 entries (`kObjectIndexStreamEntries`), and a caster's record comes after two records for each object, so the stream's end is what is checked. With the most objects a pass takes, 130,047 casters still fit.
- `SceneFrame` does not call it yet: Day 651 has a task for that and for the room the buffers get.
- `renderer_bench --section shadows --rhi null` (Release, Ryzen 9 7950X3D, median): 4 views over 1,000 objects 0.09 ms, over 10,000 1.4 ms; 90 views over 1,000 objects 0.31 ms, over 10,000 0.66 ms. In the 4-view scenes every object is a caster.
- Tests: 7 cases in `tests/renderer/shadow_casters_test.cpp` on the null device. 21 faults planted one at a time in copies of the sources are each caught.
- Affected tests, plain: `ran 704 of 5851 tests (phases: 3 4 5 6 35; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 104 s`, all passed. asan: `ran 625 of 4982 tests (phases: 3 4 5 6 35; flavors: asan; ...)`, all passed. tsan: `ran 346 of 4539 tests (phases: 3 4 5 6 35; flavors: tsan; ...)`, 345 passed and 1 skipped. `--all -L docs` 13 of 13. GCC with `--unity=off` builds clean.
- Not run: Windows and macOS (Days 664, 665).
- Pages touched: `docs/guide/renderer.md` ("Shadow casters"), `docs/reference/`.

## Post-implementation code review

`/code-review high` on the day's diff: no important issues.
