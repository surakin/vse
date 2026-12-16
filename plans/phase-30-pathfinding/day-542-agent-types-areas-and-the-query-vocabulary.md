# Phase 30 / Day 542 — Agent Types, Areas, Filters and the Core Types

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 541.

The vocabulary every later day uses: who walks (an agent type), what the ground is (an area), what a query may cross (a filter), and the checked, small value types that name places on the mesh.

## Tasks

- [x] `nav::AgentType` (radius, height, max climb, max slope, walkable-surface rules), at most 8 per mesh; `nav::AreaId` (0 to 63: 0 is not walkable, then ground, water, road, door, jump and user areas), `nav::AreaCost` per area and a `nav::Filter` (include and exclude flags, a cost per area, the agent type); defaults documented.
- [x] `nav::PolyRef`, `nav::TileRef`, `nav::NodeRef`: generational ids (a tile's salt changes when it is replaced, so a stale reference is refused, not misread), packed in 64 bits; `nav::Status` (value-returning errors, no exceptions: `Ok`, `InvalidParam`, `OutOfNodes`, `PartialPath`, `Stale`, `Corrupt`, ...).
- [x] Math helpers in the module over the engine's vector types, using `+ - * / Sqrt` only (the determinism rule of Day 541): 2D cross and dot in the XZ plane, point in polygon, closest point on a segment and on a triangle, segment against segment, polygon area; each with a test and a table of hand-computed cases.
- [x] The settings declared with `settings::Registry` (`nav.query_budget_nodes`, `nav.max_agents`, `nav.tile_rebuilds_per_frame`, `nav.debug_draw`), with their env and flag names, and nothing read by `getenv` (`config_access_check`).
- [x] Tests: reference packing round trips and stale detection; a filter's cost table; the math helpers on degenerate input (zero-length segments, collinear triangles, NaN and infinity: refused by status, never a crash).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The module has its vocabulary types with documented contracts and hostile-input tests, and no later day needs to invent a name.

## Notes

- Done 2026-12-16 (Linux): `engine/navigation/{status,refs,types,nav_math,nav_settings}.{h,cpp}` and `navigation.h`; tests `tests/navigation/{types,math,settings}_test.cpp`; the guide page `docs/guide/navigation.md` and the generated `docs/reference/navigation.md`. The module is also registered in `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `tests/phases.txt` (phase 30, with its flavors) and `docs/reference/modules.txt`; the lint baseline has the new module at 0 known findings.

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high` over Days 541 and 542 together: 7 findings, 7 fixed.
- **The module did not compile without unity** (an include of the foundation `types.h` from inside `engine/navigation` found `navigation/types.h` first; the unity build hid it). Fixed by renaming it `nav_types.h`; every header and source was then compiled alone with `-fsyntax-only` and passes. No test can catch this inside a unity build, so the check was run by hand; recorded here.
- `PolygonAreaXZ` and `TriangleAreaXZ` returned twice the area under a name and a comment that said the area: renamed `PolygonArea2XZ`, `TriangleArea2XZ`, docs and guide corrected.
- `PointInConvexPolygonXZ` answered true for a polygon with no area (every vertex equal, or collinear): now false; a regression test covers coincident and collinear polygons (fails without the fix).
- The degenerate-triangle comment said "longest edge" where the code takes the closest of the three edges: corrected.
- `navigation.h` claimed to hold constants: now says it is the umbrella header.
- The `WalkableCosine` and `STATUS.md` findings are under Day 541.
