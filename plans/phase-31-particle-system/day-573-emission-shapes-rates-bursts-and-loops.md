# Phase 31 / Day 573 — Emission: Shapes, Rates, Bursts, Loops and Prewarm

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Day 572.

Where and when particles are born.

## Tasks

- [ ] The shapes of Day 570 (point, sphere, hemisphere, box, disc, cone, edge) sample a position and a direction from `Random` streams, with the surface-only and the volume variants, a spread angle for the cone and the arc of the disc; every sampling uses `+ - * /` and `Sqrt` only (no trigonometry in the reference step: the unit-circle and cone samples use the exact rational-and-`Sqrt` constructions the physics module's samplers use, or a pinned lookup table; the spike of Day 569 names which).
- [ ] The mesh-surface shape: an emitter reads a minted mesh (`MeshData`) and picks a triangle by an area-weighted cumulative table built at load (deterministic, binary search by the random value) and a point in it; a skinned mesh is out (a bone-attached emitter is a transform follow, Day 587).
- [ ] The spawn schedule: a rate accumulator that carries the fractional particle across steps (so 10 per second at 60 Hz spawns on every sixth step, exactly), bursts at times (with a count and an optional repeat interval), looping with a duration, a start delay, and prewarm (the emitter starts as if it had run for its lifetime: the reference runs the steps at load, with a bound).
- [ ] Local and world simulation space: a local emitter's particles move with it (the emitter's matrix is applied when drawn and when sampling directions), a world emitter's particles stay where they were born when it moves; the inherited velocity factor.
- [ ] Tests: the number of particles spawned over 10 s equals the integral of the rate to within one particle, a burst spawns its count in one step, a loop repeats at its period, prewarm equals running the steps, the shapes' samples lie on or in the shape (a million samples) and their mean and spread are right.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Every shape, a rate with a fractional carry, bursts, loops and prewarm work on the reference simulator and are tested against their definitions.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
