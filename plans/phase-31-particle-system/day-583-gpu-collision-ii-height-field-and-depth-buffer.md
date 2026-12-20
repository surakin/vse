# Phase 31 / Day 583 — GPU Collision II: the Terrain Height Field and the Depth Buffer

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 580 and 582, Phase 28 (terrain).

What the GPU path can collide with beyond the analytic set, now that the renderer's depth image is available to the pass. Split from Day 580 (2026-12-19, at the user's decision) and from Day 582 (2026-12-20, at the user's decision: the draw pass is a day of its own).

## Tasks

- [x] The terrain's height texture (`R16_UNorm`, bound read-only with its bounds and scale): a particle under the ground is moved up and bounced along the normal from four height taps; the CPU path needs the same rule on the same height data (no second copy: the emitter reads the terrain's own source), so the CPU twin is part of this task and the oracle compares them.
- [x] Depth-buffer collision (the choice of Spike 5): the previous frame's depth buffer sampled in the simulation pass, the particle's view-space position tested against the reconstructed surface with a thickness, pushed out along the normal rebuilt from depth differences; off-screen and occluded particles do not collide (documented); a per-emitter flag, off by default; the depth buffer is a sampled input of the simulation pass in the render graph.
- [x] **The depth-collision cost is measured here:** the cost of the depth read per particle at 100,000 and 1,000,000 on the real device; keep or drop the mode by it.
- [x] Tests: the height field against the CPU twin (the Day 579 tolerance); the depth collision against a CPU model of the same depth image (a rendered cube and floor): a falling particle stops on the floor and does not pass through the cube's visible faces; resize and reset.
- [x] Guide: the table of what each collision mode can hit gets its rows, and the rule for choosing the simulator (`auto` falls back to the CPU simulator for an emitter that asks for the physics world).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A GPU emitter collides with the terrain and the visible depth (or the depth mode is dropped by its measured cost), and the guide says what it cannot see.

## Notes

- Written 2026-12-20 by splitting Day 582; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 7 findings, 5 fixed, 2 declined.

- **Fixed (important):** every `Record` wrote the depth view into one shared buffer, so a later emitter overwrote an earlier one's view. Each depth-using `Record` now gets its own region of a per-frame buffer (64 per frame), and a step without a depth image binds one shared set built once.
- **Fixed (important):** `Record` could return false after it had recorded barriers. The upload and the bind group now come before the first command.
- **Fixed (important):** an empty or damaged `GpuTerrainCollider` made `MakeGpuSimParams` return Ok and the shader index wildly. It now returns `InvalidParam`, and `SetSimulation` refuses a missing texture or one whose size is not the sample counts (regression assertions in "TerrainCollision: heights, hits and what it refuses" and "what the GPU takes and refuses").
- **Fixed (nit):** the depth pixel is clamped to the image in the shader. The per-step cost for emitters without depth (finding 7) is gone with the shared set.
- **Declined (nit):** `TerrainCollision` keeps a pointer to the texture's kept pixels. Re-reading through `LevelTexels` for every texel would cost a call per tap; the class doc now says the texture must outlive it, which the shared pointer guarantees (a `Destroy` of a shared texture is the owner's contract).
- **Declined (nit):** the single-precision inverse of the depth camera. The thickness of the screen-space mode is an approximation by design (the guide says so); a camera with a 100000:1 far/near ratio loses metres at depth near 1, which is the same loss the depth image itself has.

Runs: plain `ran 801 of 5515 tests (phases: 3 4 5 31; flavors: plain; ...)`, asan `ran 735 of 4572`, tsan `ran 438 of 4180` (GPU cases excluded), `-L docs` 13 of 13, 0 failed (reduced); GCC non-unity clean. Depth cost (bench "cost of the collision modes", ring upload and readback included): 0.91 to 1.02 million particle-steps per ms with depth against 0.98 to 1.12 without (about 8 per cent), height field and analytic plane 0 to 3 per cent; the mode is kept, off by default.
