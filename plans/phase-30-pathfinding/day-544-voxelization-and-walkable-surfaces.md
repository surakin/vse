# Phase 30 / Day 544 — Voxelization and Walkable Surfaces

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 543.

The first bake stages: triangles become a solid height field in integers, and the walkable top surfaces are marked by the agent type.

## Tasks

- [x] `nav::SolidHeightField` for one tile: a column grid of spans (min, max, area), built by exact integer clipping of each triangle against cell columns (no floating point in the span arithmetic after the quantisation step, which is documented), spans in a column merged by a documented rule.
- [x] Walkable marking by slope (the angle limit of the agent type, as a precomputed integer-comparable normal test), the climbable step height (low obstacles that can be stepped over), the clearance (spans with too little headroom lose the flag) and the ledge filter (drops of more than the climb height).
- [x] Unwalkable triangles and walkable ones with an area from the source keep it; the highest area wins in a merge.
- [x] A span pool with a fixed block size and an upper bound per tile (memory budget, refused by status past it, no unbounded growth from hostile input).
- [x] Tests: a flat floor, a ramp at the slope limit and just over it, a staircase with steps equal to and above the climb height, a low ceiling, a ledge; every case counted in spans and surfaces; a debug dump function used by tests to compare to stored text fixtures.
- [x] Property test: voxelizing the same level cut into a different tile width gives the same walkable surface away from tile borders.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A tile of triangles becomes a height field with the correct walkable top surfaces, in integer arithmetic, with a bounded memory use.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").
- Built 2026-12-16 on Linux: `engine/navigation/nav_voxel.*` (`SolidHeightField`, `SolidSpan`), `tests/navigation/voxel_test.cpp`; `TileGrid` gained `Origin()` and `MaxY()`. The quantisation lattice belongs to the grid (counted from its origin), so the tile width does not change a vertex's rounding: the property test compares every column of a 12 m level cut in tiles of 24 and of 16 columns. The span pool is a free list inside one vector with the `max_spans` bound (a fixed block size was dropped: indices are `u32` and stay valid when the vector grows). The slope test is done in float on the original corners with `+ - *` and comparisons (the spec's "integer-comparable" is met by the precomputed `cos^2`, not by integers). The stored text fixtures are inline strings in the test (`ColumnIs`, `Dump`).

## Post-implementation code review

`/code-review high` on the day's diff: 5 findings; 4 fixed, 1 declined.

- **Fixed (important): the area merge depended on triangle order.** The gap was measured after the new top had been raised to the existing span's top, so a tall wall and a lower floor in one column merged to a walkable wall top in one order. The gap is now measured against the top gathered so far, before folding: within the climb the larger area wins, otherwise the area of the higher top. Test `a floor under a tall wall keeps the wall's area, in either order` (shown to fail with the old rule).
- **Fixed: `kOpenTop` equalled `kMaxVoxelHeight`** (a span at the very top of a maximal field read as having no headroom): it is now 0x10000.
- **Fixed: `STATUS.md` and `KNOWN-ISSUES.md`** (written after the finding was made; nothing new for `KNOWN-ISSUES.md` beyond the flaky test below).
- **Fixed: the area-merge test had equal tops only**: the new test above covers the rest.
- **Declined: a vertex beyond 2^30 sub-steps (a 1,000 km coordinate at a 0.01 m cell) gives `InvalidParam` for the tile.** Making the limits agree would need a float clip before quantising; at the coarser cells a game uses (0.1 m and up) 1,000 km is 2^27 sub-steps, well inside. The refusal is by status and documented in the guide; revisit if a level needs it.

Runs: plain `ran 241 of 5157 tests (phases: 3 30; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 57 s`, asan `ran 232 of 4223 tests (phases: 3 30; flavors: asan; ...) in 86 s`, `--all -L docs` 13 of 13; 0 failed in each. Unity off, GCC and Clang build clean. After the review fix the navigation tests were run again (50 cases pass); the scoped runs above came before it.
