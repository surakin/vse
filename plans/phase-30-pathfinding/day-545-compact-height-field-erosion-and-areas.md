# Phase 30 / Day 545 — The Compact Height Field, Erosion and Areas

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 544.

The walkable surface as a compact structure with neighbors, shrunk by the agent radius, with areas painted into it.

## Tasks

- [ ] `nav::CompactHeightField`: walkable spans packed into arrays by column with four neighbor links, built from the solid field; spans that cannot reach any neighbor within the climb height keep no link.
- [ ] Erosion by the agent radius: a distance-to-boundary pass over the links (the two-pass chamfer distance in integers), and the removal of every span closer to a border or an obstacle than the radius.
- [ ] Area painting: convex polygon volumes and box and cylinder volumes in world space set the area of the spans inside (water, road, door, no-go), applied in a documented order; the volumes come from the source (`GeometrySource` areas) or from a list the host gives.
- [ ] A median filter on the area ids (as an option) to remove single-cell noise.
- [ ] Tests: a corridor narrower than twice the radius disappears, a wider one keeps a centre strip; a pillar leaves a ring of removed spans; painted volumes on partial spans; the distance field of a room compared with a hand-computed table.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A tile has a compact, eroded surface with areas, ready for region building.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
