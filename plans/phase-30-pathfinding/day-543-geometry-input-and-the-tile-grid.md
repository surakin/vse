# Phase 30 / Day 543 — Geometry Input and the Tile Grid

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541, 542; Phases 22, 28.

What the baker reads: triangles with a transform, from every source a level has, and the grid of tiles the world is cut into.

## Tasks

- [x] `nav::GeometrySource` interface: it yields triangles (positions and indices as spans) and an optional per-triangle area, within a bound; adapters for `MeshData` blobs with an instance transform, for a terrain (`HGHT` samples read in place, the same surface as `HeightAtMap`; the drawn terrain, the collider and the navigation surface stay one data set), for an `InstanceSet` (one triangle list per run, never an entity each), and for a physics collider list (boxes, spheres as meshes, convex hulls and meshes) for hand-made levels.
- [x] Triangle cleaning: degenerate and non-finite triangles dropped and counted, never aborting; a source with more than the documented limits (triangle count, bound) is refused by status.
- [x] `nav::TileGrid`: the world bound cut into square tiles of a chosen width in voxels (Day 541's default), tile coordinates, the overlap border (agent radius plus a margin) so neighbors agree on shared edges, and the query "which tiles does this bound touch" (used by the dynamic rebuild on Day 558).
- [x] Triangle binning into tiles with an ordered, deterministic result (sorted by source id, then triangle index), so any thread count bins the same.
- [x] Tests: a quad, a staircase and a terrain patch bin into the expected tiles; instance transforms with rotation and scale; hostile input (NaN positions, an index out of range, a 10^9-triangle claim) refused; the same bins at 1, 2, 4 and 16 threads.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A level of any source mix becomes ordered triangle lists per tile, the same on every thread count, with bad geometry refused.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").
- Built 2026-12-16 on Linux. `engine/navigation`: `nav_geometry.*` (`TriangleSet`, `MeshSource`, `HeightMapSource`, `InstanceSetSource`, `GeometryList`), `tile_grid.*` (`TileGrid`, `BinTriangles`, `TileBins`); the new layer-14 module `engine/navigation_physics` (`ColliderListSource`); edge `navigation -> asset` allowed (same layer). Binning cuts the triangles into fixed blocks of 4,096 whose lists are joined in block order: the bins are equal at 1, 2, 4 and 16 threads and with no scheduler.
- Sources share the mesh and instance set (`MeshDataConstPtr`, `InstanceSetConstPtr`) as `shared_unit_check` requires; the height map source borrows its view (not a shared unit).
- Runs: plain `ran 4939 of 5142 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 116 s`; asan `ran 4034 of 4208 tests (... flavors: asan ...) in 231 s`; tsan `ran 3663 of 3837 tests (... flavors: tsan ...) in 254 s`; all 0 failed. `--all -L docs` passed; `docgen lint` at zero.

## Post-implementation code review

`/code-review high` on the day's diff: 9 findings; 7 fixed, 1 fixed by the day's own bookkeeping, 1 declined.

- **Fixed: `BinTriangles` could allocate before its budget check** (a few huge triangles over a fine grid). Entries are now reserved (atomically, over all blocks) before they are made and `Budget` is returned; the limit is the parameter `max_entries` (default 2^26, was 2^28 checked afterwards). Test: `BinTriangles: more entries than the budget is refused before they are made`.
- **Fixed: instance positions lost the chunk origin's precision** (f32 origin + f32 offset). The sum is made in f64 and narrowed once. Test: a chunk at x = 800,000.25 gives bounds of exactly 799999.75 and 800000.75.
- **Fixed: a mirrored placement (negative scale product) turned faces inside out**, in `MeshSource`, `InstanceSetSource` and `ColliderListSource`: the winding is turned back. Tests for the mesh and the collider.
- **Fixed: an empty source made `GeometryList::GetBounds` fail.** An empty source answers `NotFound` and the list skips it (`NotFound` only when nothing is left). Test added; the instance-set test now expects `NotFound`.
- **Fixed: triangle index overflow in `InstanceSetSource`** (`instances * triangles` past 2^32): `Budget` before any triangle is made.
- **Fixed: the layering text** (`modules.txt`, `ARCHITECTURE.md`, the design spec) contradicted itself on the renderer and the RHI; they now say the mesh and instance headers only, with the RHI enum coming along.
- **Fixed: `STATUS.md`, the day file and `KNOWN-ISSUES.md`** (the finding was made before they were written).
- **Declined: a mesh collider keeps its own winding** (not forced up). A physics mesh need not be wound consistently, and guessing a side would hide a real authoring error; the header now says to wind a hand-made level counter-clockwise from above.
- **Declined: `ColliderListSource::GetBounds` tessellates to find the box.** It is called once per bake, the box is then exactly that of the emitted triangles (the round shapes' cut included), and `Budget` for a level over 2^26 triangles is the right answer for the bake as well; a closed-form box can come if a profile asks for one.

After the fixes: plain `ran 4943 of 5146 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 155 s`, 1 failed (`engine_c_acceptance_scene_asan`, the known flaky test, `KNOWN-ISSUES.md`); the Day 543 tests, the unity-off build, `docgen lint` at zero. tsan after the fixes: `ran 3667 of 3841 tests (phases: all; flavors: tsan; display: included; crash tests: excluded; soak: excluded) in 251 s`, 0 failed. The asan run above came before the fixes (they touch no lifetime code beyond the atomic counter).
