# Phase 30 / Day 548 — Polygon Meshes and the Detail Mesh

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 546.

The contours become convex polygons with neighbors, plus a detail mesh that follows the ground's height.

## Tasks

- [ ] Triangulation of each contour by ear clipping with a fixed vertex order, then merging triangles into convex polygons of at most 6 vertices by the longest shared edge first (ties by index), the per-tile polygon and vertex limits documented and refused past.
- [ ] Polygon adjacency: every edge has its neighbor polygon or a tile-border portal with the border side; vertex welding across the tile.
- [ ] The detail mesh: extra height samples inside each polygon (sample distance and maximum error from the settings) so a ramp or terrain follows the ground between polygon vertices; used by the height query and the debug draw, not by the search.
- [ ] `nav::TileData`: the polygons, vertices, detail triangles, areas and flags, the off-mesh slots (Day 554), the bound and the compact field kept for the dynamic layer (Day 558), all in one packed layout with offsets, never pointers (the same rule as the other minted blobs).
- [ ] Tests: convexity of every polygon on a set of levels, neighbor symmetry (A lists B means B lists A), the area of the polygons covers the walkable surface within a tolerance, the detail mesh error against the source triangles within the bound.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A tile of triangles bakes to a navigation tile: convex polygons, neighbors and a detail mesh, equal on every run.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
