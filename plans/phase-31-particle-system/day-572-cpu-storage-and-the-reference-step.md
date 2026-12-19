# Phase 31 / Day 572 — The CPU Storage and the Reference Step

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 570-571.

The reference simulator: the one the hash, the fallback and the GPU oracle are defined on.

## Tasks

- [ ] `ParticleBuffer` (`particles/particle_buffer.h`): a fixed-capacity ring per emitter in structure-of-arrays form (position, velocity, age, lifetime, size, rotation, angular velocity, colour, the spawn index, a flags byte), allocated once from the emitter's capacity (no allocation while stepping); the live window is `[first, first + count)` modulo capacity.
- [ ] `CpuEmitterState` and `StepEmitter(state, desc, dt, time)`: ages the window, retires the oldest particles whose age reached their lifetime (the ring is in spawn order, so retirement is from the front; a particle with a shorter lifetime inside the window is flagged dead and skipped by the draw and the hash), integrates velocity and position semi-implicitly with a fixed `dt`, applies the curves over age and spawns the step's new particles at the back; the spawn parameters come from `Random` keyed by the spawn index, so a particle is a pure function of (seed, index, time of spawn).
- [ ] The state hash (`StateHash(state)`): a fixed-order hash of every live particle's bits, the order being the spawn index; pinned golden hashes for the three reference scenes (a fountain, a burst and a loop with prewarm).
- [ ] Fixed time steps: the emitter advances in steps of `particles.step` (default 1/60 s), a frame of any length runs a whole number of steps and keeps the remainder, so the result does not depend on the frame rate (a test: 60 Hz and 144 Hz frames give the same state at the same simulated time).
- [ ] Budget behaviour: when the ring is full the emitter drops the step's spawns (never the oldest live particle) and counts them in `Stats::dropped`; a test of a hostile emitter whose lifetime is 1e9 s.
- [ ] Tests: equality with a closed-form ballistic path (position within 1e-5 of the formula after 2 s), the age and retirement rules, the frame-rate independence and the pinned hashes; a micro-benchmark line for 100,000 particles on one thread recorded in the day file.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** One emitter steps on one thread deterministically, to a pinned hash and a closed-form check, without allocating.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
