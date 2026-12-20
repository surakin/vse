# Phase 31 / Day 583 — GPU Collision II: the Terrain Height Field and the Depth Buffer

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 580 and 582, Phase 28 (terrain).

What the GPU path can collide with beyond the analytic set, now that the renderer's depth image is available to the pass. Split from Day 580 (2026-12-19, at the user's decision) and from Day 582 (2026-12-20, at the user's decision: the draw pass is a day of its own).

## Tasks

- [ ] The terrain's height texture (`R16_UNorm`, bound read-only with its bounds and scale): a particle under the ground is moved up and bounced along the normal from four height taps; the CPU path needs the same rule on the same height data (no second copy: the emitter reads the terrain's own source), so the CPU twin is part of this task and the oracle compares them.
- [ ] Depth-buffer collision (the choice of Spike 5): the previous frame's depth buffer sampled in the simulation pass, the particle's view-space position tested against the reconstructed surface with a thickness, pushed out along the normal rebuilt from depth differences; off-screen and occluded particles do not collide (documented); a per-emitter flag, off by default; the depth buffer is a sampled input of the simulation pass in the render graph.
- [ ] **The depth-collision cost is measured here:** the cost of the depth read per particle at 100,000 and 1,000,000 on the real device; keep or drop the mode by it.
- [ ] Tests: the height field against the CPU twin (the Day 579 tolerance); the depth collision against a CPU model of the same depth image (a rendered cube and floor): a falling particle stops on the floor and does not pass through the cube's visible faces; resize and reset.
- [ ] Guide: the table of what each collision mode can hit gets its rows, and the rule for choosing the simulator (`auto` falls back to the CPU simulator for an emitter that asks for the physics world).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A GPU emitter collides with the terrain and the visible depth (or the depth mode is dropped by its measured cost), and the guide says what it cannot see.

## Notes

- Written 2026-12-20 by splitting Day 582; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
