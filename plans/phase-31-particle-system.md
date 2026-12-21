# Phase 31 — Particle System

**Status: planned (added 2026-12-19, the user's request: "the engine lacks a particle system"; the 27 day files written the same day, a 28th added 2026-12-20 by splitting Day 582 and a 29th on 2026-12-21 by splitting Day 585, Days 569-597). Day 569 done 2026-12-19 (the design spec and spikes; `CURRENT_PHASE` is 31). Next: Day 570.**

**Depends on:** Phase 5 (the renderer core: the G-buffer, the lighting pass and the forward pass after the tonemap, `docs/superpowers/specs/2026-11-04-renderer-design.md`), Phase 8 (the RHI reset: every new GPU owner keeps its CPU source and rebuilds), Phase 2 (the job scheduler), Phase 17 (ECS components), Phase 18 (spatial: culling, the hash grid), Phase 22 (the asset pipeline: minted blobs for emitter assets), Phase 24 (the C API), Phase 25 (physics: collision queries), Phase 26 (audio: optional sound on events), Phase 27 (scripting), Phase 28 (the sky and instancing: the draw-path conventions to follow). Phase 30 (navigation) is not a dependency.
**Goal:** effects that are many small short-lived things: smoke, fire, sparks, dust, rain, magic and impacts. An emitter makes particles under rules that are data, the simulation runs on the job scheduler, and the renderer draws the whole set as a few instanced billboard, mesh or ribbon draws.
**Definition of done:** a demo scene shows a fire with smoke, a spark burst on impact, rain with splashes and a trail, on Vulkan, Direct3D 12 and Metal through the RHI only, with the particle state hash equal at 1 to 16 threads (a fixed order and no global random state) on the CPU simulator, and the GPU simulator equal to it within a stated tolerance; an emitter asset is minted from a text source, loaded from the asset manager, set from the ECS, the C API and scripts, and survives a device reset; the budget (a most-particles limit per emitter and per world) holds under a hostile emitter asset.

## Days

Design and setup (569), the vocabulary, the asset and the CPU reference simulator (570-576), the GPU simulator (577-581), drawing (582, 584-586) with the height-field and depth colliders after the pass (583), one emitter on two simulators (587), the engine surfaces (588-592), Windows and macOS (593-594, the user's), demo and benchmarks (595), closing (596).

569. [Design Spec, Spikes and Phase Setup](phase-31-particle-system/day-569-design-spec-spikes-and-phase-setup.md)
570. [The Vocabulary, the Random Source, the Settings and the Module](phase-31-particle-system/day-570-vocabulary-random-settings-and-the-module.md)
571. [The Emitter Asset: Text Source, Blob and Minter](phase-31-particle-system/day-571-emitter-asset-source-blob-and-minter.md)
572. [The CPU Storage and the Reference Step](phase-31-particle-system/day-572-cpu-storage-and-the-reference-step.md)
573. [Emission: Shapes, Rates, Bursts, Loops and Prewarm](phase-31-particle-system/day-573-emission-shapes-rates-bursts-and-loops.md)
574. [Forces, Noise Fields and Curves over Life](phase-31-particle-system/day-574-forces-noise-fields-and-curves.md)
575. [Collision with the World on the CPU](phase-31-particle-system/day-575-cpu-collision-with-the-world.md)
576. [The CPU Scheduler: Many Emitters, Budgets and Equal Results at Any Thread Count](phase-31-particle-system/day-576-cpu-scheduler-budgets-and-thread-equality.md)
577. [RHI: Indirect Draws and Dispatches](phase-31-particle-system/day-577-rhi-indirect-draws-and-dispatches.md)
578. [GPU Storage, the Spawn Upload and the Reset Rule](phase-31-particle-system/day-578-gpu-storage-spawn-upload-and-the-reset-rule.md)
579. [The GPU Simulation: the Compute Pass and the CPU Oracle](phase-31-particle-system/day-579-gpu-simulation-compute-pass.md)
580. [GPU Collision: Planes, the Height Field and the Depth Buffer](phase-31-particle-system/day-580-gpu-collision-planes-height-and-depth.md)
581. [Sorting for Blended Particles](phase-31-particle-system/day-581-sorting-for-blended-particles.md)
582. [The Particle Pass: Billboards in the HDR Target](phase-31-particle-system/day-582-the-particle-pass-billboards-in-the-hdr-target.md)
583. [GPU Collision II: the Terrain Height Field and the Depth Buffer](phase-31-particle-system/day-583-gpu-collision-ii-height-field-and-depth-buffer.md)
584. [Sprite Looks: Flipbooks, Soft Particles and Velocity Stretch](phase-31-particle-system/day-584-sprite-looks-flipbooks-soft-particles-and-stretch.md)
585. [Mesh Particles](phase-31-particle-system/day-585-mesh-particles.md)
586. [Ribbon Trails](phase-31-particle-system/day-586-ribbon-trails.md)
587. [Lighting Particles: Emissive and Lit Sprites](phase-31-particle-system/day-587-lighting-particles-emissive-and-lit-sprites.md)
588. [One Emitter, Two Simulators: Selection, Fallback, Switching and Reset](phase-31-particle-system/day-588-one-emitter-two-simulators.md)
589. [Particles in the ECS and the Scene](phase-31-particle-system/day-589-particles-in-the-ecs-and-the-scene.md)
590. [Sub-Emitters and Events](phase-31-particle-system/day-590-sub-emitters-and-events.md)
591. [Particles from Scripts](phase-31-particle-system/day-591-scripts.md)
592. [Particles in the C API](phase-31-particle-system/day-592-the-c-api.md)
593. [Debug Draw, Statistics and the Tools](phase-31-particle-system/day-593-debug-draw-statistics-and-tools.md)
594. [Windows: Direct3D 12 for the Phase's Features (the user's day)](phase-31-particle-system/day-594-windows-direct3d-12.md)
595. [macOS: Metal for the Phase's Features (the user's day)](phase-31-particle-system/day-595-macos-metal.md)
596. [The Demo Scene and the Benchmarks](phase-31-particle-system/day-596-demo-and-benchmarks.md)
597. [Docs, Tutorials, Closing Runs and the Phase Review](phase-31-particle-system/day-597-docs-tutorials-closing-runs-and-review.md)

## Key deliverables

- **Design spec and spikes first** (as every phase): how the GPU simulation is stored and fed (the user has decided the GPU is preferred), the particle storage layout (structure of arrays, chunked, a fixed capacity per emitter), the random source (a per-emitter counter-based generator, no global), sorting for blended particles, and the cost per 100,000 particles measured.
- **Emitter description as data:** spawn rate and bursts, a lifetime range, shapes (point, sphere, box, cone, mesh surface), initial velocity and size, and curves over life for size, colour, rotation and alpha; a text source form and a minted, versioned blob like every other asset (deterministic mint, checked on load, refused when hostile).
- **Forces and collision:** gravity, drag, wind and noise fields; an optional collision against the physics world through its query interface (kill, bounce or stick), and against the depth buffer only if it fits the RHI.
- **Rendering:** camera-facing and velocity-stretched billboards, textured sprites with a flipbook (atlas animation), mesh particles through the instance path, and ribbon trails; additive and alpha blending in the forward pass after the tonemap, soft particles against the depth buffer, a per-emitter sort option; lit particles are a later item unless a spike shows they are cheap.
- **ECS and scene:** `ParticleEmitter` components, a system that steps them in fixed steps on the scheduler, culling through the spatial module (an emitter has bounds; an invisible one may sleep or keep running by its setting), and level of detail by distance.
- **Engine surfaces:** the C API (create and remove emitters, play, stop, burst, set parameters), the script bindings (`particles.*`, each marked `pure`, `world-read`, `world-write` or `main-thread-only`; a script never holds a pointer), a debug draw of the bounds and the counts, and the settings (`particles.*`: the particle budgets and the quality level).
- **Windows and macOS** days for the phase's features (the user's days, as in Phases 28 and 30), a demo and benchmarks, then the closing day: the tutorials, the glossary terms, the guide page, the full suite in every flavor and the uncapped review.

## Notes / open questions

- **Not a visual-effects graph.** A node-based effects editor and the Niagara-style module stack are Phase 33's and Phase 36's business; this phase is the runtime and the data format they would write.
- **Determinism.** The step uses `+ - * /` and `Sqrt` only, with a fixed particle order and per-emitter counter-based random numbers, like physics and navigation, so the state hash is the same at any thread count. Whether the hash is also equal across machines, or compared within a tolerance as audio is, is decided in the design spec (the draw is never compared).
- **Mobile and web.** The storage and the draw path stay free of anything a later Android, iOS or WebGPU backend could not do (`plans/future/`); a GPU path, if any, is an addition behind the same emitter description.
- **Sound and physics.** An emitter may raise an event on spawn or on a collision (for a sound or a decal); it never owns audio voices or bodies itself.
- The open items go into the design spec on Day 569.

## Decisions

- **The GPU simulation is preferred, with a CPU fallback (the user, 2026-12-19).** One emitter description and two simulators behind it. `particles.simulation = auto` runs the GPU simulator whenever the device can (compute and storage buffers in the vertex and compute stages) and the emitter's features exist on the GPU, and the CPU simulator otherwise (the null device, a headless run, a device without compute, an emitter that needs the physics world, a failed GPU allocation); `gpu` and `cpu` force one (Day 588).
- **The CPU simulator is the reference.** It is the fallback, the oracle the GPU is tested against and the only one with a state hash; a particle is a pure function of the emitter's description, its seed, its spawn index and the time (a counter-based random source on 32-bit integers, written in C++ and Slang with equal bits), so the integer-derived fields (ages, lifetimes, spawn parameters) are equal on both simulators and the float fields agree within a tolerance fixed by Day 569's spike. The GPU path gives the same bytes run to run on one device (no atomics on the particle data) and is compared across machines within a tolerance, like audio; sub-emitters on the GPU are a set, not an order (Day 590).
- **No particle state is kept for a reset or a switch: it is replayed** from the CPU-kept description, seed, age and schedule (Days 578 and 588), the rule every GPU owner of the engine follows.
- **The GPU path needs no read-back for its ordinary work** (the CPU knows how many it spawned and the live window of the ring); indirect draws and dispatches are added to the RHI (Day 577) for what the GPU alone knows: the sub-emitters' counts and the sorted lists. Direct3D 12 and Metal get them on the user's days (593, 594).
- **The GPU path does not collide with the physics world** (it cannot ask it); it collides with planes, the terrain's height texture and the visible depth buffer (Day 580); an emitter that needs the physics world runs on the CPU simulator.
- **Rendering joins the existing frame:** one pass between the lighting and the tonemap, depth read-only, one vertex shader for both simulators (the CPU path uploads its live particles in the GPU's layout).
- **Not in this phase:** a node-based effects editor and a Niagara-style module stack (Phases 33 and 36), refraction and distortion, shadows from or onto particles, GPU fluid or cloth, volumetric smoke, and decals.

## Open questions

None for the user now; Day 569 may start (`CURRENT_PHASE` is still 30 until it does).
