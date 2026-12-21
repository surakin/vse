# Phase 31 / Day 586 — Ribbon Trails

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572, 578, 579, 585.

A ribbon behind a moving particle.

## Tasks

- [ ] Ribbons: a trail per particle (or per emitter for a single moving emitter) built from the particle's position history sampled every `trail_step` seconds into a ring of up to 32 points per particle; the vertex shader builds a camera-facing strip from the ring (vertex pulling), the width and colour by the position along the trail, the UV running along the length; the history is part of the particle's storage (a second ring, in the layout of Day 578) and of the replay rule.
- [ ] The history on the GPU: the compute pass appends a point when the step crosses a sample time (the time is the particle's age, an integer step count, so the CPU and GPU agree on which points exist); the CPU path stores the same.
- [ ] Limits: trail points per particle and per world are budgeted (`particles.max_trail_points`); a hostile emitter asking for a million is refused by `Validate`.
- [ ] Tests: a ribbon behind a particle on a circle has the expected vertex count and no gap, and equals the CPU's history on the oracle scene; reset.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Particles may draw as ribbon trails on both simulators, within their budgets.

## Notes

- Split from Day 585 on 2026-12-21 at the user's word; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
