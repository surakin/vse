# Phase 30 / Day 544 — Voxelization and Walkable Surfaces

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 543.

The first bake stages: triangles become a solid height field in integers, and the walkable top surfaces are marked by the agent type.

## Tasks

- [ ] `nav::SolidHeightField` for one tile: a column grid of spans (min, max, area), built by exact integer clipping of each triangle against cell columns (no floating point in the span arithmetic after the quantisation step, which is documented), spans in a column merged by a documented rule.
- [ ] Walkable marking by slope (the angle limit of the agent type, as a precomputed integer-comparable normal test), the climbable step height (low obstacles that can be stepped over), the clearance (spans with too little headroom lose the flag) and the ledge filter (drops of more than the climb height).
- [ ] Unwalkable triangles and walkable ones with an area from the source keep it; the highest area wins in a merge.
- [ ] A span pool with a fixed block size and an upper bound per tile (memory budget, refused by status past it, no unbounded growth from hostile input).
- [ ] Tests: a flat floor, a ramp at the slope limit and just over it, a staircase with steps equal to and above the climb height, a low ceiling, a ledge; every case counted in spans and surfaces; a debug dump function used by tests to compare to stored text fixtures.
- [ ] Property test: voxelizing the same level cut into a different tile width gives the same walkable surface away from tile borders.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A tile of triangles becomes a height field with the correct walkable top surfaces, in integer arithmetic, with a bounded memory use.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
