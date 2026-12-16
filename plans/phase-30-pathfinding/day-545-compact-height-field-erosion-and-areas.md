# Phase 30 / Day 545 — The Compact Height Field, Erosion and Areas

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 544.

The walkable surface as a compact structure with neighbors, shrunk by the agent radius, with areas painted into it.

## Tasks

- [x] `nav::CompactHeightField`: walkable spans packed into arrays by column with four neighbor links, built from the solid field; spans that cannot reach any neighbor within the climb height keep no link.
- [x] Erosion by the agent radius: a distance-to-boundary pass over the links (the two-pass chamfer distance in integers), and the removal of every span closer to a border or an obstacle than the radius.
- [x] Area painting: convex polygon volumes and box and cylinder volumes in world space set the area of the spans inside (water, road, door, no-go), applied in a documented order; the volumes come from the source (`GeometrySource` areas) or from a list the host gives.
- [x] A median filter on the area ids (as an option) to remove single-cell noise.
- [x] Tests: a corridor narrower than twice the radius disappears, a wider one keeps a centre strip; a pillar leaves a ring of removed spans; painted volumes on partial spans; the distance field of a room compared with a hand-computed table.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A tile has a compact, eroded surface with areas, ready for region building.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").
- Built 2026-12-16 on Linux: `engine/navigation/nav_compact.*` (`CompactHeightField`, `CompactSpan`, `AreaVolume` with `MakeBoxVolume`/`MakeCylinderVolume`/`MakePolygonVolume`, `RadiusCells`), `tests/navigation/compact_test.cpp`; `SolidHeightField` gained `Origin()`, `CellSize()` and `CellHeight()`. Links are `u8` layer numbers (at most 254 walkable spans a column, else `Budget`). Volumes come from a list the host gives; painting volumes from `GeometrySource` areas is not built (a source's triangles already carry their area into the spans). Painting never revives a removed span, so a no-go volume painted before `ErodeWalkableArea` widens by the radius and one painted after does not.

## Post-implementation code review

`/code-review high` on the day's diff: 7 findings, all fixed.

- **Fixed (important): `First` returned the next column's first span for an empty column** (and one past the end for the last): it now answers `kNoSpan`. Test `an empty column has no first span...` (fails with the old `First`).
- **Fixed (important): `PaintVolumes` on an empty or never-built field** divided by a zero cell size (a NaN cast) and indexed empty arrays: it returns early, and skips a volume whose `vertex_count` is out of range.
- **Fixed: `RadiusCells`** cast a NaN or huge quotient to `u32`: it now clamps (a bad cell size counts as 1) and the header says so.
- **Fixed: `ErodeWalkableArea` capped the radius at 127 cells silently**: documented in the header.
- **Fixed: the culling test used `>` for the far edge** (`>=` now: the volume is skipped explicitly).
- **Fixed: a dead line and an undocumented layout in `MedianFilterAreas`**.
- **Fixed: this file's runs line and `STATUS.md`** (below).

Runs: plain `ran 250 of 5166 tests (phases: 3 30; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 39 s`, asan `ran 241 of 4232 tests (phases: 3 30; flavors: asan; display: excluded; crash tests: excluded; soak: excluded) in 37 s`, `--all -L docs` 13 of 13, 0 failed in each; unity off, GCC and Clang build clean. They came before the review fixes; the navigation tests were re-run after them.
