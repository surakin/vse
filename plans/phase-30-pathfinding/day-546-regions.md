# Phase 30 / Day 546 — Regions and Layers

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 545.

The surface is divided into simple regions that become polygons: a watershed partition made deterministic.

## Tasks

- [ ] The distance field of the open space (the second pass over the links; the highest value inside each room) and the watershed fill from the peaks down, in a fixed scan order, so the numbering of regions never depends on thread count or hash order.
- [ ] Region merging and filtering: regions under a minimum area removed, small ones merged into a neighbor, and a region that touches a tile border keeps its id for the border (the border regions are kept apart so tiles can later meet).
- [ ] The monotone partition as the alternative (faster to bake, longer thin polygons): a build option `nav::RegionMethod::{Watershed, Monotone}`, both tested, the default the one the Day 541 spike picked.
- [ ] Layer partition: overlapping regions (a bridge over a road) get separate layers, so the contour step does not mix them; the number of layers per tile is bounded.
- [ ] Tests: a room with a pillar, two rooms and a doorway, a bridge over a corridor, a spiral ramp; region count and areas against stored fixtures; the same bake twice and at 1 and 16 threads gives equal region ids.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Every tile's walkable surface is partitioned into numbered regions, identically on every run.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
