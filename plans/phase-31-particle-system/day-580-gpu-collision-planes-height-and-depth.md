# Phase 31 / Day 580 — GPU Collision: Planes, the Height Field and the Depth Buffer

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 575, 579, Phase 28 (terrain).

What the GPU path can collide with, since it cannot ask the physics world.

## Tasks

- [x] Analytic colliders in a small array in the parameter buffer per emitter (up to 8 planes, spheres and boxes, the same descriptions the CPU path takes, so one emitter description works on both): kill, bounce (restitution, friction), stick; the shader code follows the CPU code operation for operation so the oracle test holds.
- [~] (moved to Day 582, 2026-12-19, at the user's decision: it needs the renderer's depth image and terrain data) The terrain's height texture (`R16_UNorm`, bound read-only with its bounds and scale): a particle under the ground is moved up and bounced along the normal from four height taps; the CPU path uses the height field of the physics module when present, and the same height data otherwise (Phase 28 keeps one copy: the emitter reads the terrain's own source, no second copy).
- [~] (moved to Day 582, 2026-12-19, at the user's decision: it needs the renderer's depth image and terrain data) Depth-buffer collision (the choice of Spike 5): the previous frame's depth buffer sampled in the compute pass, the particle's view-space position tested against the reconstructed surface with a thickness, pushed out along the normal rebuilt from depth differences; off-screen and occluded particles do not collide (documented); a per-emitter flag, off by default; needs the depth buffer as a sampled input of the simulation pass in the render graph.
- [~] (moved to Day 582, 2026-12-19, at the user's decision: it needs the renderer's depth image and terrain data) **The depth-collision cost is measured here** (Day 569 could not: the renderer's depth image is needed): record the cost of the depth read per particle at 100,000 and 1,000,000 on the real device and keep or drop the mode by it. Oracle tests: planes and the height field against the CPU reference (the tolerance of Day 579); the depth collision against a CPU model of the same depth image (a rendered cube and floor), checking that a falling particle stops on the floor and does not pass through the cube's visible faces; resize and reset.
- [x] Guide: a table of what each collision mode can and cannot hit, and the rule for choosing the simulator (`auto` falls back to the CPU simulator for an emitter that asks for the physics world).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A GPU emitter collides with the analytic set (planes, balls, boxes) with kill, bounce and stick, equal to the CPU reference within the tolerance; the height field and the depth buffer moved to Day 582 (the guide says what the GPU path cannot hit).

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 6 findings.

- Fixed: the guide edit had dropped the paragraph on the CPU-fed schedule, the parameter buffer and the reset tier (restored), and the table of what each mode can hit was missing (added); the shader now kills a particle on an answer that is not a number, as `ParticleHitValid` does, and skips a segment that is not finite; the snapshot semantics of the analytic set are documented (header, guide).
- Declined: no regression test for the not-a-number kill (the analytic set cannot produce one; the physics world is CPU-only); the shader's array sizes are tied to `kGpuMaxSolids` by a comment and by the `static_assert` on the whole block's size, which fails if either side changes.
- Deviation: the day's guide task asks for the rule of choosing the simulator (`auto`); there is no simulator choice in code yet (Day 586), so the guide states what each mode can hit and the fallback rule is written there.

Runs: plain `ran 785 of 5499 tests (phases: 3 4 5 31; flavors: plain; ...)`, asan `ran 719 of 4556`, tsan `ran 434 of 4176`, `-L docs` 13 of 13; 0 failed (reduced); GCC non-unity clean.
