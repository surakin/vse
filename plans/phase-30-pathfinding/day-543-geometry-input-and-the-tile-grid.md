# Phase 30 / Day 543 — Geometry Input and the Tile Grid

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541, 542; Phases 22, 28.

What the baker reads: triangles with a transform, from every source a level has, and the grid of tiles the world is cut into.

## Tasks

- [ ] `nav::GeometrySource` interface: it yields triangles (positions and indices as spans) and an optional per-triangle area, within a bound; adapters for `MeshData` blobs with an instance transform, for a terrain (`HGHT` samples read in place, the same surface as `HeightAtMap`; the drawn terrain, the collider and the navigation surface stay one data set), for an `InstanceSet` (one triangle list per run, never an entity each), and for a physics collider list (boxes, spheres as meshes, convex hulls and meshes) for hand-made levels.
- [ ] Triangle cleaning: degenerate and non-finite triangles dropped and counted, never aborting; a source with more than the documented limits (triangle count, bound) is refused by status.
- [ ] `nav::TileGrid`: the world bound cut into square tiles of a chosen width in voxels (Day 541's default), tile coordinates, the overlap border (agent radius plus a margin) so neighbors agree on shared edges, and the query "which tiles does this bound touch" (used by the dynamic rebuild on Day 558).
- [ ] Triangle binning into tiles with an ordered, deterministic result (sorted by source id, then triangle index), so any thread count bins the same.
- [ ] Tests: a quad, a staircase and a terrain patch bin into the expected tiles; instance transforms with rotation and scale; hostile input (NaN positions, an index out of range, a 10^9-triangle claim) refused; the same bins at 1, 2, 4 and 16 threads.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A level of any source mix becomes ordered triangle lists per tile, the same on every thread count, with bad geometry refused.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
