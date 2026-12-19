# Phase 31 / Day 570 — The Vocabulary, the Random Source, the Settings and the Module

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Day 569.

The types every later day uses, and the module that holds them.

## Tasks

- [ ] `engine/particles` registered (`docs/reference/modules.txt`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt`, `ARCHITECTURE.md`, `BUILD.md` if a prerequisite changed): `Status`, `ParticleHandle` (a generational handle to a playing emitter), `EmitterId`, the units (metres, seconds, radians) and the limits (`kMaxEmitterParticles`, `kMaxCurvePoints`) as named constants.
- [ ] `EmitterDesc` and its parts as plain value types with a `Validate()` that returns a `Status` and never aborts: the spawn (rate per second, bursts at times with a count, loop and duration, prewarm), the lifetime range, the shape (point, sphere, hemisphere, box, disc, cone, edge; the mesh surface comes on Day 573), the initial speed, direction spread and angular velocity, the size and rotation ranges, the colour range, the simulation space (local or world) and the capacity.
- [ ] `Curve` and `Gradient`: a piecewise-linear curve of up to `kMaxCurvePoints` points over normalised age (size, speed multiplier, alpha), and a colour gradient over age, evaluated with `+ - * /` only; `Curve::Validate` refuses unsorted points and non-finite values; the same evaluation is written in the shader on Day 579 and compared.
- [ ] `Random` (`particles/random.h`): the counter-based generator chosen on Day 569, `Random::U32(seed, index, stream)`, `Random::Unit(...)` in `[0, 1)` and `Random::InShape(...)` helpers; no global and no state; a pinned test of the first 16 outputs for fixed inputs and a distribution test (mean, no repeats over a million indices).
- [ ] Settings (`particles.*`, `settings::Registry`, flags and environment names declared with them): `particles.simulation` (`auto`, `gpu`, `cpu`; default `auto`), `particles.max_particles` (a world budget), `particles.max_per_emitter`, `particles.quality` (`low`, `medium`, `high`: a multiplier on spawn rates and a limit on sorted emitters), `particles.enabled`; classified by cost for `ApplySettings` (no restart; the simulator switch is Day 586's).
- [ ] Hostile-description tests: a NaN, an infinity, a negative lifetime, a count of four billion, 1,000,000 curve points and an unsorted curve are each refused by `Validate` with a status and never abort or allocate without a bound.
- [ ] Guide page `docs/guide/particles.md` created with the vocabulary and the facts of this day's API (reference style; no tutorial before the last day).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The types, the random source, the settings and the module exist, are documented and tested, and a hostile description is refused by value.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
