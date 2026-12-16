# Phase 30 / Day 551 — A* Over Polygons

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 550.

The path query: the cheapest route over polygons, with area costs and filters.

## Tasks

- [x] `NavMeshQuery::FindPath(start, end, filter) -> PolyPath`: A* with the node pool of Day 550, a binary-heap open list with a fixed tie rule (by node index) so two equal-cost routes always resolve the same way, the heuristic scaled by the cheapest area cost so it stays admissible, the cost of crossing a polygon taken from edge midpoints; `PartialPath` when the goal is not reached (the closest node is returned).
- [x] Per-agent filters: excluded flags, area costs and agent types respected; a filter that excludes the start or the goal returns a status, never a path through excluded ground.
- [x] The query budget: the search stops after `nav.query_budget_nodes` expansions with a partial result and `Status::OutOfNodes` flagged; the node pool is bounded per query.
- [x] Tests: a maze of rooms (the optimal route length checked against a Dijkstra reference over the same graph on 1,000 random start and goal pairs); area costs steering a path around water; a filter that closes a door; equal-cost tie cases give the same path on every run; the budget case.
- [x] Bench (a test with the `soak` label for the long form): queries per second on a city-sized mesh, recorded in the day file. **Result:** 505 polygons (a 48 m maze), 2000 random reachable queries in 158.2 ms, 12644 queries/s, in the unoptimized `-g` build on the Linux machine (2026-12-16).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Paths are optimal for the graph, tied the same way every run, bounded in cost and filtered per agent.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

Runs: plain `ran 313 of 5230 tests (phases: 3 30; flavors: plain; ...)`, asan `ran 304 of 4296 tests (phases: 3 30; flavors: asan; ...)`, `--affected --soak` `ran 314 of 5230 tests (phases: 3 30; flavors: plain; ...; soak: included)`, docs 13 of 13; 0 failed; Clang unity and GCC unity-off build clean; tsan not run (no concurrency code). Pages touched: `docs/guide/navigation.md`, `docs/reference/`, `ARCHITECTURE.md`.

`/code-review high`: 7 findings; 6 fixed, 1 fixed without a regression test.
- `FindPath` allocated a scratch vector per call: the path is written back to front into the caller's vector.
- The guide and header said `nav.query_budget_nodes` was the default of `SetBudget`, but nothing reads it (it is the frame's shared budget, Day 553): the docs now say 2000 per search.
- `NodePool::Find`/`FindOrAdd` defaults made `Find(poly)` find only the start node: the defaults are gone and the docs say lookup is by crossing.
- A pool that overflowed but still reached the goal returned `Ok` with a route that may not be the cheapest: it returns `OutOfNodes` with that route now. No regression test: with the pool a search keeps a goal crossing only if it was added before the pool filled, and a sweep of pool sizes on the maze never produced that case, so the branch is covered by reading only.
- A badly wrapped doc comment (formatter), an unused include, and STATUS.md/day-file records: fixed.
