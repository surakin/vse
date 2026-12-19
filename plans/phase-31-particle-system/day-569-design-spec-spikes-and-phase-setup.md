# Phase 31 / Day 569 — Design Spec, Spikes and Phase Setup

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Phase 30 complete on Linux (the Windows and macOS days, 566 and 567, are done).

Start the phase: write the particle design, settle the open points by measurement, and set up the test phase. The user has decided (2026-12-19): **the GPU simulation is preferred, with a CPU fallback**; the spikes find how, not whether.

## Tasks

- [ ] `scripts/test-phase.sh --start-day`; `CURRENT_PHASE` becomes 31 in this commit (CLAUDE.md: it changes only in the commit that starts the phase); `tests/phases.txt` gains the label `31` in its header comment and every new test of the phase carries it; `STATUS.md` says the phase started.
- [ ] Write `docs/superpowers/specs/2026-12-NN-particles-design.md` (date of the day): the emitter description as data, **one description and two simulators** (the CPU simulator is the reference, the fallback and the only one with a state hash; the GPU simulator is the default when the device can run it), the storage layouts, the draw path, the module split, the determinism rule for each simulator, the budgets and the reset rules.
- [ ] **Spike 1, the cost of the two simulators:** a throwaway simple step (gravity, drag, a lifetime) on the CPU (one thread and the scheduler at 4 and 16) and as a compute shader on the real GPU, for 10,000, 100,000 and 1,000,000 particles; record the time, the bytes moved per frame and the break-even point. Expected: the GPU wins well above 20,000 particles; the CPU path must stay usable up to the default budget.
- [ ] **Spike 2, the GPU storage without indirect commands:** a ring buffer per emitter in a storage buffer (the CPU knows how many particles it spawned each step, so the live window of the ring is known without a read-back; a dead particle inside the window is drawn with size 0) against an append list with a GPU counter and indirect draws. Record the cost of each and what the RHI lacks (it has no indirect draw or dispatch today); the day 577 content follows from the pick, and sub-emitters (Day 588) are the case that needs GPU-side counts.
- [ ] **Spike 3, one random source on both:** a counter-based generator on 32-bit integers (a hash of the emitter seed, the particle's spawn index and a stream number, no state), written once in C++ and once in Slang; the two give equal bits for 10 million draws (integer arithmetic is exact on both), so a particle's spawn parameters are the same on the CPU and on the GPU. Record the generator chosen and the float conversion (`u32` to `[0, 1)`).
- [ ] **Spike 4, equality of the float step:** the same 1,000-particle scene on the CPU and the GPU after 2 simulated seconds; record the largest position difference (the plan's tolerance is 1e-3 m for ballistic particles) and whether FMA contraction on the GPU is the cause; decide the test tolerance and whether the shader may be written to avoid FMA (`precise`).
- [ ] **Spike 5, collision on the GPU:** a depth-buffer collision (screen-space: read the depth of the frame before, push a particle out along the reconstructed normal) against analytic planes and spheres and the terrain's `R16_UNorm` height texture; record what each costs, what each cannot do (off-screen, behind objects) and which of the three are in the phase (the CPU path collides through the physics world's query interface; the GPU path does not and the guide says so).
- [ ] **Spike 6, drawing:** one instanced draw of camera-facing quads with the vertex shader reading the particle from the storage buffer (vertex pulling) against a vertex buffer written by the compute pass; blending (additive, alpha, premultiplied) in the HDR target after lighting and before the tonemap with the depth buffer read-only, as the sky pass does; the cost of the fill rate of 100 overlapping 1 m quads at 1080p; the cost of a depth-sorted pass (a GPU bitonic sort) against no sort for additive.
- [ ] **Spike 7, the capability and the fallback test:** what `rhi::Caps` must report for the GPU path (compute, storage buffers in the vertex stage, the work group sizes) on Vulkan, Direct3D 12, Metal and the null device; the null device and a headless run use the CPU path; how a run-time switch between the simulators keeps the particles (replay from the emitter's age, possible because the random source has no state; record how long the replay takes for a 5 s lifetime).
- [ ] **Module split** recorded in the spec and the first `ARCHITECTURE.md` edit (proposed, the spec decides, following `navigation` and `navigation_physics`): `engine/particles` (vocabulary, the emitter description, the random source, the CPU simulator, the asset blob; depends on foundation, jobs and asset only), `engine/particles_render` (the GPU storage, the compute simulator, the draw pass; above `renderer`), `engine/particles_physics` (collision through the physics query interface; above `physics`) and the ECS components, the system, the C API and script pieces in the existing homes of those layers; no module includes one above it.
- [ ] Decisions recorded in the spec and `PLAN.md` (assumption #36: particles are one description with a CPU reference and a GPU default, deterministic on the CPU, within a tolerance on the GPU), the Phase 31 plan's "Decisions" and the day files 570-595 adjusted if a spike changed their scope.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (a planning and spike day: no `/code-review`; code written for a spike is deleted, or kept under `tests/` or `tools/` only if it has a test).

**Done:** The spec is written and committed, the seven spikes have recorded results, `CURRENT_PHASE` is 31, the phase label is in `tests/phases.txt`, and every later day file is consistent with the spikes.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- Written 2026-12-19 with the phase plan; the user's decision (the GPU preferred, the CPU as the fallback) is in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(A planning and spike day: no code review.)
