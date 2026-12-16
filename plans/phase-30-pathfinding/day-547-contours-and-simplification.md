# Phase 30 / Day 547 — Contours and Simplification

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 546.

The region outlines: traced, simplified within an error bound and made to agree across tile borders.

## Tasks

- [x] Contour tracing: for each region, the border walked around the outside and around holes, giving closed loops of vertices with the neighbor region id on each edge.
- [x] Simplification (Douglas-Peucker style) with a maximum error in cells and a maximum edge length, keeping vertices where the neighbor changes, so two regions always share the same vertices on their common edge; no floating point except where the day documents it.
- [x] Holes merged into their outer contour by the shortest valid bridge, with a deterministic tie rule.
- [x] Tile borders: the vertices on a tile edge are put on the same positions from both sides (the border is simplified with the same rule on both tiles, from the border data both read), so the two meshes meet without cracks.
- [x] Tests: a square, an L, a room with a pillar (a hole), a ring; contour vertex counts and edge errors within the bound; two adjacent tiles' shared edge equal vertex for vertex; hostile cases (a one-cell region, a region of the whole tile).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Regions have simplified, closed contours that agree across tile borders.

## Notes

- Tile borders: the band's regions are not traced, so a region meeting the band has portal edges along the tile line, and footprint ends on it are vertices from either tile (tested on two tiles). Vertices from region changes on the line can differ between the two tiles; matching those is the polygon stage's portal overlap (Day 548 and the runtime mesh).
- Contours stay in field cells; the border offset is applied when polygons are made.

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 8 findings.

- **Fixed:** a gap between neighbouring regions where a one-cell obstacle touched their shared edge at a corner (found by a random probe of the reviewer: 8 of 400 fields): a corner where three regions meet (a wall counts as one) is now always kept, from both sides; the new test "contours cover exactly the cells of the regions" fails without it. A hole that cannot be joined no longer drops the outline silently: `Build` returns `Budget`. A hole is owned by the first outline that contains any of its corners, not only the leftmost. Region ids above the region count are `InvalidParam`. Insertions and removals are in place (no vector rebuilt per vertex). The needless `friend` is gone. The bookkeeping (this record, `STATUS.md`) is done.
- **Declined in part:** a test of the hole-bridge failure and of an unowned hole: no fixture produces either (the failure needs every diagonal blocked); the ring test is the pillar test (a region around a hole), and the error bound is checked by the staircase test (loose against tight vertex counts), not by measuring each edge.

Runs: plain `ran 276 of 5192 tests (phases: 3 30; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, asan `ran 267 of 4258`, `--all -L docs` 13 of 13, 0 failed; tsan not run (no concurrency code); clean with Clang, GCC and unity off. Pages touched: `docs/guide/navigation.md`, `docs/reference/navigation.md`.
