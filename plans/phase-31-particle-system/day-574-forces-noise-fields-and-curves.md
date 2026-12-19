# Phase 31 / Day 574 — Forces, Noise Fields and Curves over Life

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572-573.

What moves a particle after it is born.

## Tasks

- [ ] The force set, each a pure function of position, velocity and age: gravity (a vector and a scale), linear and quadratic drag, a constant and a gusting wind, a point attractor and a vortex (axis, strength, falloff), and a radial force; combined in a fixed order each step.
- [ ] A noise field: a deterministic 3D value or gradient noise on integer lattice hashes (the `Random` hash of the lattice point, no table), with a curl-noise force from finite differences of a potential field, an amplitude, a frequency and a time scroll; the same code in the shader on Day 579.
- [ ] Over-life curves apply to the speed multiplier (a scalar on the velocity, relative to the spawn velocity), the size (uniform or per axis), the rotation rate, the alpha and the colour gradient; a particle's colour is `start_colour * gradient(age / lifetime)`.
- [ ] Integration is semi-implicit Euler at the fixed step, stable for the drag and the vortex at the documented limits (the guide gives the largest drag-times-dt); a test of energy and position against closed forms for gravity and linear drag, and of the vortex's radius staying within a bound.
- [ ] The force and noise evaluation writes into the reference step without a virtual call and without a branch per particle on the kind (the forces are sorted by kind once per emitter); a micro-benchmark line recorded.
- [ ] Pinned hashes extended with a smoke scene (drag, wind and curl noise) and a sparks scene (gravity, drag, size over life).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The forces, the noise field and the curves run on the reference simulator against closed forms and pinned hashes.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
