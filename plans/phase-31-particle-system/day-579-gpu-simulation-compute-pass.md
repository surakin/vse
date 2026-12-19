# Phase 31 / Day 579 — The GPU Simulation: the Compute Pass and the CPU Oracle

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572-574, 577-578, Spikes 3 and 4 of Day 569.

The step of Days 572 to 574, written in Slang, run as one dispatch per emitter per fixed step and checked against the reference.

## Tasks

- [ ] `shaders/particles_sim.comp.slang`: reads the spawn record, spawns the step's particles (the `Random` of Day 570 in Slang, bit-equal), ages the window, integrates the forces and the noise field of Day 574, applies the curves of Day 570, writes the slots; one thread per slot of the window, work groups of 64 (the sizes in the spec), the dispatch counts from the CPU-known window (no indirect command needed for this pass).
- [ ] Permutations (the shader permutation system, one source): the force kinds present, local or world space, the collision mode (none; Day 580 adds the others); an emitter picks its permutation once at creation, so there is no branch per particle on a kind.
- [ ] Barriers through the render graph: the simulation pass declares the particle buffer as written, the draw pass reads it; the per-frame order is spawn upload, simulate, (sort), draw.
- [ ] The oracle test (`tests/particles_render/gpu_oracle_test.cpp`): for the fountain, burst, sparks and smoke scenes the GPU result read back after 2 simulated seconds equals the CPU reference within the tolerance fixed on Day 569 (position and velocity per particle by spawn index; the ages and lifetimes bit-equal because they are integer-derived), and the live counts are equal; the test is skipped, loudly, on a device without compute (the null device).
- [ ] Same-device determinism: the same scene twice on one device gives the same bytes (the pass has no atomics on the particle data, so the order does not matter); recorded in the guide as the GPU path's guarantee, with the reason the hash is defined on the CPU path only.
- [ ] `shader_mint` gains a per-shader option that passes `-fp-mode precise` to `slangc` (it emits `NoContraction`: Day 569's spike found the GPU fuses multiply-adds otherwise, 11,204 of 800,000 spawn values off by one bit), and every particle shader is minted with it; the equality-critical step uses `+ - *` only (reciprocals come from the CPU as constants), and the oracle test pins **exact equality** for the `+ - *` scenes (a tolerance of 1e-4 m and 1e-4 m/s for scenes with noise, a square root or a division). SPIR-V minted; DXIL and Metal on the Windows and macOS days (the equivalent switch: `-Gis` for DXC, no fast math for Metal); a benchmark line (particles per millisecond at 100,000 and 1,000,000) recorded in the day file and compared with Day 569's spike.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The compute simulator reproduces the reference scenes within the stated tolerance, equal in counts and in the integer-derived fields.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
