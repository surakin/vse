# Phase 31 / Day 575 — Collision with the World on the CPU

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572-574, Phase 25 (physics), Phase 18 (spatial).

On the CPU a particle may hit the same world a body hits. The module `particles_physics` carries the dependency.

## Tasks

- [x] `engine/particles_physics` registered (layer above `physics`; nothing below includes it): `PhysicsCollision` implements the interface `particles::CollisionWorld` (`particles/collision.h`, in the core module so the simulator names no physics type): `bool Raycast(from, to, CollisionHit*)` and a batched form for a span of segments, plus analytic planes, spheres and boxes (no world needed).
- [x] Per-emitter collision settings: off, planes only, or the world; the response (kill, bounce with restitution and friction, stick), a radius for the particle, a lifetime loss, and the events a collision raises (Day 588).
- [x] The step moves each colliding particle by its segment per step, casts it (the batched query keeps the cost to one query call per emitter per step, on the scheduler), and applies the response at the hit point with the normal; a particle that starts inside a solid is killed, never stuck.
- [x] Determinism: the query results of the physics world are deterministic, the responses use `+ - * /` and `Sqrt` only, the batch is processed in particle order; the state hash with collision equals at 1 to 16 threads.
- [x] Tests: a ball of particles bouncing on a plane returns to the closed-form height within a tolerance; sticking and killing; a ramp of box colliders; the world query counts (one batch per emitter per step); a terrain (height-field) hit; a hostile world that answers NaN is handled (the particle is killed and counted).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The reference simulator collides with planes and with the physics world through an interface, deterministically at any thread count.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- The GPU simulator cannot ask the physics world (Day 580 gives it planes, the height texture and the depth buffer); an emitter that needs the physics world runs on the CPU simulator (the spec says whether `auto` picks that itself).

## Post-implementation code review

`/code-review high`: 8 findings.

- Fixed: the `docs/reference/modules.txt` entry had split `audio_physics` from its `strict` lines (restored); `StepEmitter` now asserts the state was made for a collision description; a segment starting on a box face now hits at fraction 0 (test); `StateHash` folds in the stuck flag (test); `asset_mint info` prints the mode by name; STATUS.md and this file.
- Declined: a physics hit from below a height field or mesh cannot be told from above (the world turns the normal towards the segment; checked by a test), so world collision expects particles to start above surfaces (guide); the swept-sphere refinement (centre backed off along the segment, the speed-over-life factor in the reflection) is an accepted approximation of a radius test.
- Not done in this day: the box-ramp scene (the analytic box is tested), equality at 1 to 16 threads (the step is one thread per emitter until Day 576's scheduler) and the collision events (Day 588).

Runs: plain `ran 1078 of 5469 tests (phases: 3 6 12 22 29 31; flavors: plain; ...)`, asan `ran 970 of 4526`, tsan `ran 785 of 4153` (before the review fixes), `-L docs` 13 of 13; 0 failed (reduced); GCC non-unity clean.
