# Phase 30 / Day 550 — The Runtime Navigation Mesh

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 549.

The loaded mesh: tiles linked into one searchable surface, and the point queries every other day uses.

## Tasks

- [x] `nav::NavMesh` (created from a blob or empty with a tile grid): tiles added and removed by coordinates, each add linking the tile's border portals to its neighbors on all sides (the off-mesh slots wait for Day 554); a replaced tile bumps its salt so old `PolyRef`s fail (`Status::Stale`).
- [x] `FindNearestPoly(point, extents, filter)` through a bounded search of the tile grid, `ClosestPointOnPoly`, `PolyHeight` (through the detail mesh), `IsValidPolyRef`, `PolyArea` and `PolyFlags`.
- [x] `nav::NavMeshQuery`: the per-thread query object that owns its node pool and open list (the mesh itself is read-only during queries; tile add and remove are applied at a sync point, Day 553's rule), created and reused without allocating in the steady state.
- [x] Connected components: a component id for each polygon computed per mesh (updated on tile changes), so "is there any route" is a lookup (the reachability query).
- [x] `CLAUDE.md` gets the bullet "Navigation goes through one module" (a game never writes a private A* or `walk to`; the module is `engine/navigation`, `PLAN.md` assumption #35).
- [x] Tests: nearest-point accuracy on a staircase and a ramp; a ray of queries against a brute-force reference over every polygon; stale references after a tile replace; adding tiles in different orders gives the same link table.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A mesh loads, links its tiles and answers the nearest-point, height and reachability queries.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

Runs: plain `ran 307 of 5223 tests (phases: 3 30; flavors: plain; ...)`, asan `ran 298 of 4289 tests (phases: 3 30; flavors: asan; ...)`, docs 13 of 13; 0 failed; Clang unity and GCC unity-off build clean; tsan not run (no concurrency code). Pages touched: `docs/guide/navigation.md`, `docs/reference/`, `ARCHITECTURE.md`, `CLAUDE.md`.

`/code-review high`: 9 findings; 8 fixed, 1 partly declined.
- A polygon with `kFlagDisabled` was still returned by `FindNearestPoly` (the default filter passes it through its walk bit): disabled polygons are never returned now (test added).
- A tile of another size was accepted: vertices beyond the tile's cells are refused (test added).
- `Init` with the mesh's own grid emptied it before reading it: arguments are copied first (test added).
- `LinkTableHash` mixed in salts: it now hashes tile and polygon indices.
- `LoadBlob` relinked every tile up to five times: relinking is deferred and done once per tile.
- `OpenList::Clear` left `heap_index` set (a later push read out of range): it resets them (test added); the `Push` comment corrected.
- `NodePool::Reset` rewrote the whole table: it clears only the used places.
- STATUS.md and this record written.
- Declined: the 16-bit salt still wraps after 65535 changes of one tile place; refusing the 65536th change would make a long session fail, so the limit is documented in the header.
- Not changed: `Relink` still scans a neighbour tile's polygons for each portal edge (quadratic per tile pair); fine at tile sizes of a few hundred polygons, to be indexed if Day 559's streaming shows it.
