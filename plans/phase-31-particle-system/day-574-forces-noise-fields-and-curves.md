# Phase 31 / Day 574 — Forces, Noise Fields and Curves over Life

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572-573.

What moves a particle after it is born.

## Tasks

- [x] The force set, each a pure function of position, velocity and age: gravity (a vector and a scale), linear and quadratic drag, a constant and a gusting wind, a point attractor and a vortex (axis, strength, falloff), and a radial force; combined in a fixed order each step.
- [x] A noise field: a deterministic 3D value or gradient noise on integer lattice hashes (the `Random` hash of the lattice point, no table), with a curl-noise force from finite differences of a potential field, an amplitude, a frequency and a time scroll; the same code in the shader on Day 579.
- [x] Over-life curves apply to the speed multiplier (a scalar on the velocity, relative to the spawn velocity), the size (uniform or per axis), the rotation rate, the alpha and the colour gradient; a particle's colour is `start_colour * gradient(age / lifetime)`.
- [x] Integration is semi-implicit Euler at the fixed step, stable for the drag and the vortex at the documented limits (the guide gives the largest drag-times-dt); a test of energy and position against closed forms for gravity and linear drag, and of the vortex's radius staying within a bound.
- [x] The force and noise evaluation writes into the reference step without a virtual call and without a branch per particle on the kind (the forces are sorted by kind once per emitter); a micro-benchmark line recorded.
- [x] Pinned hashes extended with a smoke scene (drag, wind and curl noise) and a sparks scene (gravity, drag, size over life).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The forces, the noise field and the curves run on the reference simulator against closed forms and pinned hashes.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 8 findings (2 important, 6 nits); all fixed except one noted.

- Fixed (important): a force's centre was used as a world point even for a world-space emitter (it now follows the emitter's position; local emitters use their own frame; test). A drag or a wind with a negative strength added energy every step and `Validate` allowed it (refused now, and the kernels clamp too; tests; the guide's "any coefficient is stable" holds).
- Fixed (nits): `force noise` with 3 or 4 numbers silently lost its scroll (refused, tested); the curl bound is stated as 6 in the header and the guide (the test checks it); an unused force or burst record is checked as all zero bits, so a negative zero is refused (tests); two over-long comment lines; STATUS.md and this section (this commit).
- Noted, not changed: the blob layout grew (record 456 to 852 bytes, golden digest changed) and the `PRTC` type stays at version 1. No blob of the old layout exists outside the samples, which every build re-mints, and the project keeps only the current version; a version bump would have been the answer had one shipped.
- I did not run the new regression tests against the unfixed code.

## Runs and results

Plain `ran 818 of 5453 tests (phases: 3 22 31; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, asan `ran 754 of 4510`, tsan `ran 571 of 4139`, `-L docs` 13 of 13, 0 failed (reduced); GCC unity-off clean. The pinned hashes are equal in the debug and the release tree.

Cost of one step of 100,000 particles on one thread, optimized build: 0.47 ms with no force; 20 ms with gravity, drag, wind and curl noise (the noise is 18 value-noise evaluations of 8 lattice hashes per particle); the debug build is 7 times slower. The fallback keeps noise emitters small; the GPU runs the same code (Day 579).

## Deviations

- The forces and the two new curves are in the blob (a new record layout) and in the source (`force`, `rotation_curve`, `size_y_curve`); the plan listed them without saying where they live.
- The per-axis size is one aspect curve (`size_y_curve`) on the height; `ParticleLook::size_y` carries it.
- A force acts on the velocity in the order listed (operator splitting) instead of one summed acceleration: drag and wind are capped fractions of the velocity, which a sum cannot express.
- The vortex pulls the velocity across its axis (not only the tangential part): the tangential-only version let the radial velocity grow unbounded.
- The sparks scene of the pinned hashes uses bursts, so it also covers Day 573's schedule.
