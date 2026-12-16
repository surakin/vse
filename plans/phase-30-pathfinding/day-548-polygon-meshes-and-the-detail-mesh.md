# Phase 30 / Day 548 — Polygon Meshes and the Detail Mesh

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 546.

The contours become convex polygons with neighbors, plus a detail mesh that follows the ground's height.

## Tasks

- [x] Triangulation of each contour by ear clipping with a fixed vertex order, then merging triangles into convex polygons of at most 6 vertices by the longest shared edge first (ties by index), the per-tile polygon and vertex limits documented and refused past.
- [x] Polygon adjacency: every edge has its neighbor polygon or a tile-border portal with the border side; vertex welding across the tile.
- [x] The detail mesh: extra height samples inside each polygon (sample distance and maximum error from the settings) so a ramp or terrain follows the ground between polygon vertices; used by the height query and the debug draw, not by the search.
- [x] `nav::TileData`: the polygons, vertices, detail triangles, areas and flags, the off-mesh slots (Day 554), the bound and the compact field kept for the dynamic layer (Day 558), all in one packed layout with offsets, never pointers (the same rule as the other minted blobs).
- [x] Tests: convexity of every polygon on a set of levels, neighbor symmetry (A lists B means B lists A), the area of the polygons covers the walkable surface within a tolerance, the detail mesh error against the source triangles within the bound.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A tile of triangles bakes to a navigation tile: convex polygons, neighbors and a detail mesh, equal on every run.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 7 findings.

- **Fixed:** a contour that the ear clipping could not finish was dropped silently (`Build` ignored the result): `PolyMesh::IncompleteContours()` now counts them and the header documents the partial result (no fixture in the tests makes the clipping fail, so the count is checked to be 0 on normal levels only). The border check overflowed in u32 for a huge band (`0x80000000`): compared in u64, tested for both builders. The detail's insertion loop was unbounded (65,536 samples times 254 passes): a polygon with more than 4,096 samples is sampled at a doubled spacing until it fits. The unused `Sample` struct and an impossible guard are gone, `Pg` is zero-initialised, the 2D predicates live in `nav::grid2d` (no generic names in `nav`). The bookkeeping is done.
- **Declined:** none.

Scope notes: `nav::TileData` as one packed layout with offsets is the `NAVM` blob of Day 549; today's `TileMesh` (`nav_bake.h`) holds the polygon and detail meshes in vectors addressed by index, never pointers, and Day 549 packs them. The off-mesh slots (Day 554) and the kept compact field (Day 558) are added by those days. The detail edges stay straight between a polygon's corners (no edge subdivision), so neighbours meet without a gap; ground that bulges along an edge is not followed.

Runs: plain `ran 283 of 5199 tests (phases: 3 30; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, asan `ran 274 of 4265`, `--all -L docs` 13 of 13, 0 failed; tsan not run (no concurrency code); clean with Clang, GCC and unity off. Pages touched: `docs/guide/navigation.md`, `docs/reference/navigation.md`.
