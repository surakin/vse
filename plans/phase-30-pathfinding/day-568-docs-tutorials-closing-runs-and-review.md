# Phase 30 / Day 568 — Docs, Tutorials, Closing Runs and the Phase Review

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-567.

Close the phase.

## Tasks

- [ ] Tutorials and the mental-model introduction (CLAUDE.md: they wait for the phase's last day): "Making a Level Walkable" (bake a mesh, load it, find a path), "A Crowd That Does Not Collide" (agents, goals, avoidance), "Doors and Moving Crates" (links and obstacles), compiling samples in `docs/samples`; glossary terms (navigation mesh, polygon, portal, funnel, corridor, off-mesh link, area, filter, tile cache, flow field); the guide `docs/guide/navigation.md` complete; no phase or day names (`docs_phase_check`).
- [ ] `PLAN.md` (roadmap row to complete, progress log, assumption #35 as built), `CLAUDE.md` bullet as built, `ARCHITECTURE.md`, `BUILD.md`, `STATUS.md`, `KNOWN-ISSUES.md`, `tests/module_map.txt` and `tools/module_deps_check/modules.txt` current.
- [ ] **The phase's last day runs the whole suite in every flavor:** `scripts/test-phase.sh --all --flavor all`, `scripts/test-phase.sh --all -L docs` and the demo (`navigation_demo` in a window with validation on Wayland and X11, 1,000 frames); record every `ran X of Y` line here; the Windows and macOS runs are Days 566 and 567's.
- [ ] **The end-of-phase review is uncapped (CLAUDE.md):** `/code-review high --max-findings all` over the whole phase's diff (from the commit before Day 541 to the working tree), with extra scrutiny on the blob's untrusted parsing, the generation checks of every reference, the node pool and sliced query bounds, the tile swap and its salt, the crowd's fixed order and the determinism claims; verify, fix or decline each finding as above and record the count and outcome here.
- [ ] `CURRENT_PHASE` stays 30 until the next phase's first day changes it (Phase 31, the first playable demo, once its day files exist; it will use this module for its characters).
- [ ] The Phase 31 plan is amended: the demo's agents use `engine/navigation`, and its day files get the navigation entry points.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Phase 30 is documented, the whole suite passes in every flavor on Linux, the Windows and macOS days are recorded and the uncapped review's findings are resolved.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
