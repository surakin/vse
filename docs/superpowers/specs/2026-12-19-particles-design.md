# Particle system design (Phase 31, Day 569)

Date: 2026-12-19. The user's decision (2026-12-19): **the GPU simulation is preferred, with a CPU fallback.** The spikes below found how, not whether. The throwaway spike program is `2026-12-19-particles-spikes/spike.cpp` with its shader `sim.slang` (Vulkan, headless; not repo code).

## Intent and non-goals

Effects that are many small short-lived things (fire, smoke, sparks, dust, rain, magic, impacts) as **data** (an emitter asset), simulated on the GPU when the device can and on the job scheduler otherwise, drawn as a few instanced draws, set from the ECS, the C API and scripts. Not in the phase: a node-based effects editor and module stack (Phases 33 and 36), refraction and distortion, shadows from or onto particles, fluid, cloth, volumetric smoke, decals.

## The shape of it

- **One emitter description, two simulators.** `EmitterDesc` (Day 570) is plain data; the CPU simulator (Days 572-576) and the GPU simulator (Days 578-581) implement it. `particles.simulation = auto|gpu|cpu` (default `auto`).
- **A particle is a pure function** of (description, seed, spawn index, time). Spawn parameters come from a counter-based generator on 32-bit integers, `Hash(seed, index, stream)` (spike 3); a particle's later state is the fixed-step integration of those parameters. No particle state is saved or read back for ordinary work; a reset, a device loss or a simulator switch **replays** the emitter's last lifetime.
- **The CPU simulator is the reference**: the fallback, the oracle the GPU is tested against, and the only one with a state hash (fixed particle order, `+ - * /` and `Sqrt` only, no FMA, so equal at 1 to 16 threads and on x86-64 machines, as physics and navigation are).
- **The GPU simulator** keeps one ring buffer per emitter in storage buffers (structure of arrays, capacity fixed at creation). Slot = spawn index modulo capacity. The CPU knows each step's spawn count from the schedule, so the live window `[first, first + count)` is known **without a read-back**; the per-frame upload is a small spawn record (index range and start time), not particles. A particle that died inside the window (its lifetime shorter than the window's oldest) is drawn with size 0.
- **Fallback is decided per emitter** (Day 586): the GPU simulator runs when the device executes compute (a new `DeviceCaps::compute` is added on Day 586; it is false on the null device, which records commands and executes none) and the emitter's features exist on the GPU; the CPU simulator runs on the null device, headless, with no compute, when a GPU allocation fails, and for an emitter that asks for the physics world (a GPU shader cannot ask it).
- **Drawing**: one pass between the lighting and the tonemap (as the sky pass), depth read-only, one instanced draw of quads per emitter with the vertex shader pulling the particle from the storage buffer (vertex pulling). The CPU simulator's live particles are uploaded in the GPU's layout, so there is one vertex shader and one draw path. Direct3D 12 has no base instance (`DeviceCaps::object_index_stream`), so the draw reads its emitter offset from a push constant, never from `SV_InstanceID`'s base.

## Modules (decided)

Following `navigation` and `navigation_physics`, nothing below includes anything above it:

| Module | Holds | Depends on |
|---|---|---|
| `engine/particles` | vocabulary, `EmitterDesc`, curves, `Random`, the CPU simulator, `ParticleWorld`, the `PRTC` blob, the `CollisionWorld` interface | foundation, jobs, asset |
| `engine/particles_physics` | `CollisionWorld` over the physics queries | `particles`, physics |
| `engine/particles_render` | GPU storage, the compute simulator, sorting, the pass, the ECS components and system | `particles`, renderer, rhi, ecs, spatial |
| `engine/script_particles` | `particles.*` bindings | script, `particles_render` |
| `engine/engine_c/particles_api.cpp` | the C API | as the navigation one |

The first edit of `ARCHITECTURE.md` lands with Day 570, which registers the first module; the layer numbers are fixed there from the measured includes.

## Spike results (RTX 3060, Vulkan 1.4, a 32-thread CPU; the numbers are the machine's, the shape is the point)

**1. Cost of a step** (gravity, drag, an age; every particle live; the CPU in `float` structure-of-arrays, 20 steps; the GPU 200 dispatches in one submit, so per-dispatch overhead is amortised):

| particles | CPU 1 thread | CPU 4 threads | CPU 16 threads | GPU |
|---|---|---|---|---|
| 10,000 | 0.109 ms | 0.095 | 0.313 | 0.0020 ms |
| 100,000 | 1.109 | 0.390 | 0.465 | 0.0204 |
| 1,000,000 | 10.94 | 5.00 | 1.37 | 0.189 |

The GPU is 50 to 58 times faster than one thread and 7 times faster than 16 at a million; at 10,000 particles threads do not help the CPU (the job overhead dominates) and the GPU still wins. The **CPU fallback must stay usable up to the default budget** (100,000 per world is about 1.1 ms on one thread, 0.4 on four) and the default `particles.max_particles` is 100,000 on the CPU simulator and 1,000,000 on the GPU one. **Feeding the GPU from the CPU** (the fallback's draw) costs 32 bytes per particle per frame: 0.06 ms at 10,000, 0.23 ms at 100,000, 1.5 ms at 1,000,000 (the real layout is about 48 bytes: expect 1.5 times those).

**2. Ring buffer against an append list.** An atomic append (`InterlockedAdd` on a counter, one slot per append) from a quarter of all particles on every step costs **nothing measurable** (0.1897 ms against 0.1893 ms at 1M). The atomics are not the cost, so the ring is chosen for what it avoids: no read-back and no indirect command for the ordinary work. Indirect draws and dispatches (Day 577) are for what only the GPU knows (the children of a death or a collision, a sorted list). The append's slot order is not deterministic across runs, so the sub-emitter guarantee is a **set**, not an order (Day 588).

**3. One random source on both.** `Hash(seed, index, stream)` (an xor of the three inputs multiplied by odd constants, then the `lowbias32` finaliser; `Unit` is `(hash >> 8) * 2^-24`, exact in `f32`): **0 of 10,000,000 draws differ** between C++ and Slang, and 0 of 10,000,000 float conversions. Integers are exact on the GPU, so a particle's spawn *integers* are equal on both simulators.

**4. Equality of the float step.** With the shader as `slangc` mints it today, the GPU **fuses multiply-adds**: 11,204 of 800,000 spawn values differ from the CPU in the last bit, and after 240 steps (4 s) the largest position difference is 1.3e-5 m and the largest velocity difference 1.9e-6 m/s (none over 1e-3 m; ages equal). With `slangc -fp-mode precise` (it emits `NoContraction`; the `precise` keyword alone did not) the result is **bit-equal to the CPU in every value after 60, 120 and 240 steps**. Decisions: the particle shaders are minted with `-fp-mode precise` (a `shader_mint` option, Day 579; Direct3D 12 and Metal need the equivalent, checked on Days 592 and 593); the equality-critical step uses `+ - *` only (Vulkan allows division and square root a few ULP of error, and libm functions are not in a shader), with reciprocals computed on the CPU and passed as constants. The oracle test pins **exact equality for the `+ - *` scenes on the machine the spike ran on**, and a tolerance of 1e-4 m (position) and 1e-4 m/s (velocity) for scenes with noise, square roots or division, which is also the tolerance across machines and vendors (audio's rule: bit-exact on one build, within a tolerance across machines).

**5. Collision on the GPU: not measured today** (it needs the renderer's depth image and the terrain's texture; the measurement is on Day 580). The decision stands on reading the code: the three modes are analytic planes, spheres and boxes (the same descriptions the CPU path takes), the terrain's height texture (one `R16_UNorm` read plus four taps for the normal) and the previous frame's depth buffer (one read per particle, a thickness test, a normal from depth differences; blind off-screen and behind surfaces). The physics world is **not** reachable from the GPU; an emitter that asks for it runs on the CPU.

**6. Drawing: partly measured.** The storage-buffer read in the vertex stage works on all three backends (Vulkan reads, no `vertexPipelineStoresAndAtomics` needed; Direct3D 12 and Metal read structured buffers in the vertex stage; the draw reads and never writes). Blending (additive, alpha, premultiplied) in the HDR target after lighting with a read-only depth is the sky pass's pattern. **The fill-rate figure for 1, 10 and 100 overlapping 1 m layers at 1080p and the bitonic sort cost are measured on Days 581 and 582** (they need the pass and the sort); the pass records its own timestamps (`DeviceCaps::timestamp_period_ns` is reported).

**7. Capability and fallback.** `DeviceCaps` has no compute flag (compute is implemented by all three backends and recorded by the null device); Day 586 adds `compute` (executes shaders) and the storage-in-vertex-stage rule needs no flag. **Replay cost**: on the GPU a five-second lifetime at 60 Hz is 300 dispatches (about 57 ms at 1M particles from the spike's step cost, 6 ms at 100,000); on the CPU it is 300 steps (about 330 ms at 100,000 on one thread, 120 ms on four). A switch is a settings change, not a per-frame event, so the replay runs at once, bounded by `particles.max_replay_steps` (default 600); an emitter whose replay would exceed the bound restarts from empty (logged).

## Budgets and limits

`particles.max_particles` (world; defaults above), `particles.max_per_emitter` (default 100,000), `particles.max_trail_points`, `particles.max_steps_per_update` (default 4: a hitch cannot spiral), `particles.max_replay_steps`. Every limit is checked by `Validate` and by the world, by value, never by an abort; a hostile asset or script cannot allocate beyond them.

## Determinism rule

CPU simulator: the state hash is equal at 1, 2, 4 and 16 threads and equal on x86-64 across Linux, Windows and macOS; arm64 is compared, not guaranteed. GPU simulator: the same bytes run to run on one device for the ordinary path (no atomics on the particle data); equal to the CPU bit for bit for `+ - *` scenes where the device honours `NoContraction` (measured on the RTX 3060); within the tolerance otherwise; sub-emitters on the GPU are a set. The draw is never compared bit-exactly, only to golden images within a tolerance.

## Changes to the later day files made on Day 569

Day 579 gains the `shader_mint` `-fp-mode precise` option and the exact-equality oracle; Day 580 gains the depth-collision measurement; Days 581 and 582 gain the sort and fill-rate measurements; Day 586 adds `DeviceCaps::compute`; Day 582's draw reads its emitter offset from a push constant (Direct3D 12 has no base instance).
