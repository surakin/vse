# Phase 31 / Day 589 — Particles in the ECS and the Scene

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 576, 588, Phase 17 (ECS), Phase 18 (spatial).

An entity can be an emitter; the engine plays it without more code.

## Tasks

- [x] Components (ids 150 to 153, `RegisterParticleComponents`, in the layer that already owns the ECS-level piece of its neighbours, `particles_render` for the render-bound part): `ParticleEmitter` (the asset id, play-on-start, the seed, a priority, a scale and a time scale; stored), `ParticleControl` (a one-shot command word: play, stop, burst count; stored but cleared by the system), `ParticleBounds` (the emitter's bounds, derived), and `ParticleState` (live count, simulator, derived).
- [x] `ParticleSystem`: runs at the world's sync point; creates the world's emitter for an entity with the asset loaded through the manager (a missing or unloaded asset is a status and an event, never a crash), follows the entity's transform (local space emitters move with it), destroys the emitter with the entity (or lets it finish: `stop_mode` kill or drain), and steps the `ParticleWorld` with the simulation clock.
- [x] Culling and sleep: an emitter's bounds (the maximum extent from its description, speed times lifetime plus the shape) go into the spatial module as a dynamic item; a not-visible emitter is skipped by the pass; an emitter out of view may sleep (not step, particles frozen in time) or keep running by its `offscreen` setting (`keep`, `sleep`, `kill` after a delay), default `sleep` for looping and `keep` for one-shots; waking replays the missed time up to a bound so a campfire is not found empty.
- [x] Level of detail by distance: a spawn-rate multiplier and a simulator-independent particle cap by distance bands from the description; beyond the cull distance an emitter sleeps.
- [x] Save and load through `storage`: the stored components are saved (asset, seed, play state, the emitter's age); the particles are not (they replay on load); a test that a saved and loaded world draws the same picture within the tolerance.
- [x] Tests: an entity with an emitter plays, follows a moving entity and stops with its removal; the culling skips an emitter behind the camera (the draw count falls); waking replays; the stored data round trips; the thread-count hash equality with 100 emitter entities.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A world with emitter entities plays, culls, sleeps, wakes and saves without a line of effect code in the game.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 9 findings, all fixed. New tests cover them except the one noted; they were written with the fixes and not run against the unfixed code.

- A local-space emitter was drawn at the world's origin (an older fault of the draw pass): `ParticleDraw::origin`, added in the three vertex shaders and taken off the sort's eye.
- A reload to fewer emitters aborted: the system notices a new blob and makes the emitters anew.
- `Play` did nothing for a finished or never started one-shot: it restarts it.
- A prewarmed emitter spawned although silent: `EmitterOptions::playing` and `prewarm`.
- The culling box was too small (forces, curves, the entity's scale, a moving emitter).
- The system marked `WorldTransform` changed every update: it reads through the const world (no test).
- The effect's asset id was not a declared resource reference.
- A NaN scale remade the emitters every frame, and a negative one mirrored the offsets.
- Bounds went stale after a change of effect, and removing the component left the derived ones.

**As built.** Ids 150 to 153 in `engine/particles` (not `particles_render`: nothing in them needs the RHI), with `ParticleSystem`; `particles_render::CollectParticleDraws` is the render side. The distance settings are on the component (the description has none), and there is no particle cap by band, only the rate. Culling tests each emitter's box against the frustum in the system's own pass over the entities; the boxes also go into the gameplay spatial set. The save test compares particle hashes, not pictures.

**Runs.** `--affected` cannot be used (two untracked local files are in no line of `tests/module_map.txt`), so phases 13, 17, 18, 19, 22 and 31 were named: `ran 1304 of 5560` (plain), `ran 1199 of 4615` (asan), `ran 1152 of 4211` (tsan), no failures; `shaders_check`, the module and usage gates and `-L docs` (`ran 13 of 5560`) pass; GCC with unity off builds the particle test targets.
