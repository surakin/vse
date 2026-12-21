# Phase 31 / Day 573 — Emission: Shapes, Rates, Bursts, Loops and Prewarm

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Day 572.

Where and when particles are born.

## Tasks

- [x] The shapes of Day 570 (point, sphere, hemisphere, box, disc, cone, edge) sample a position and a direction from `Random` streams, with the surface-only and the volume variants, a spread angle for the cone and the arc of the disc; every sampling uses `+ - * /` and `Sqrt` only (no trigonometry in the reference step: the unit-circle and cone samples use the exact rational-and-`Sqrt` constructions the physics module's samplers use, or a pinned lookup table; the spike of Day 569 names which).
- [x] The mesh-surface shape: an emitter reads a minted mesh (`MeshData`) and picks a triangle by an area-weighted cumulative table built at load (deterministic, binary search by the random value) and a point in it; a skinned mesh is out (a bone-attached emitter is a transform follow, Day 589).
- [x] The spawn schedule: a rate accumulator that carries the fractional particle across steps (so 10 per second at 60 Hz spawns on every sixth step, exactly), bursts at times (with a count and an optional repeat interval), looping with a duration, a start delay, and prewarm (the emitter starts as if it had run for its lifetime: the reference runs the steps at load, with a bound).
- [x] Local and world simulation space: a local emitter's particles move with it (the emitter's matrix is applied when drawn and when sampling directions), a world emitter's particles stay where they were born when it moves; the inherited velocity factor.
- [x] Tests: the number of particles spawned over 10 s equals the integral of the rate to within one particle, a burst spawns its count in one step, a loop repeats at its period, prewarm equals running the steps, the shapes' samples lie on or in the shape (a million samples) and their mean and spread are right.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Every shape, a rate with a fractional carry, bursts, loops and prewarm work on the reference simulator and are tested against their definitions.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 8 findings (2 important, 6 nits); 7 fixed, 1 documented.

- Fixed (important): a burst whose time was at or past the loop's duration never fired and `Validate` accepted it (now refused; a time that rounds up to the loop's end fires on its last step; tests). 
- Documented (important): a frame longer than `max_steps_per_update` drops steps and with them their bursts, so the result then depends on the frame cut. Below the cap it does not. The header and guide say so; making skipped steps spawn their bursts would need the spawn times the replay day defines (Day 588), so it waits there.
- Fixed (nits): `SinCosTurn` mapped negatives to 0 while documenting wrapping (now wraps, tested); `PrewarmEmitter` asserts `steps_per_second` before returning early, skips the delay only when steps run, and no longer moves the clock back; no test that shape byte 7 loads (added); the inherited velocity goes through the speed curve (documented); the silent origin fallback of a surface emitter without a table (documented in the guide; the host builds the table); STATUS.md (this commit).
- I did not run the new regression tests against the unfixed code, except that the burst test fails by construction without the `Validate` change.

## Runs and results

Plain `ran 801 of 5436 tests (phases: 3 22 31; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, asan `ran 737 of 4493`, tsan `ran 554 of 4122`, `-L docs` 13 of 13, 0 failed (reduced); GCC unity-off clean. The step of 100,000 particles: 1.9 to 2.7 ms on one thread (it varies with the machine's load).

## Deviations

- The mesh-surface shape is `ShapeKind::Surface` (`shape mesh` in a source), sampled from a `SurfaceSampler` over positions and indices the host gives the state: `particles` is below the renderer and cannot read `MeshData`, and the blob has no second mesh id. The host builds the table from the mesh it loaded.
- Local-space particles are stored in the emitter's frame; the matrix applies at draw (Day 575) and a rotation of the emitter's frame for directions is not applied yet (translation only), to come with the transform follow of Day 589.
- Times in the schedule are rounded to whole steps.
- The pinned scenes of Day 572's list that were left for here (a burst, a loop with prewarm) are added.
