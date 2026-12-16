# Phase 30 / Day 551 — A* Over Polygons

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 550.

The path query: the cheapest route over polygons, with area costs and filters.

## Tasks

- [ ] `NavMeshQuery::FindPath(start, end, filter) -> PolyPath`: A* with the node pool of Day 550, a binary-heap open list with a fixed tie rule (by node index) so two equal-cost routes always resolve the same way, the heuristic scaled by the cheapest area cost so it stays admissible, the cost of crossing a polygon taken from edge midpoints; `PartialPath` when the goal is not reached (the closest node is returned).
- [ ] Per-agent filters: excluded flags, area costs and agent types respected; a filter that excludes the start or the goal returns a status, never a path through excluded ground.
- [ ] The query budget: the search stops after `nav.query_budget_nodes` expansions with a partial result and `Status::OutOfNodes` flagged; the node pool is bounded per query.
- [ ] Tests: a maze of rooms (the optimal route length checked against a Dijkstra reference over the same graph on 1,000 random start and goal pairs); area costs steering a path around water; a filter that closes a door; equal-cost tie cases give the same path on every run; the budget case.
- [ ] Bench (a test with the `soak` label for the long form): queries per second on a city-sized mesh, recorded in the day file.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Paths are optimal for the graph, tied the same way every run, bounded in cost and filtered per agent.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
