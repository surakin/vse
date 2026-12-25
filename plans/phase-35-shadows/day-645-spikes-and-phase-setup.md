# Phase 35 / Day 645 — Spikes and Phase Setup

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Phase 34; the design approved by the user.

The design's three guesses are measured before anything is built on them. Spike code is throwaway and is not committed; the numbers are.

## Tasks

- [x] `CURRENT_PHASE` becomes 35; the phase file's status says in progress; `PLAN.md` gets an assumption (one setting, plain 2D tiles, one shader function, every light casts unless it says no).
- [x] Record the starting cost: `renderer.gpu_timings` of the game's level standing still and with `--crowd 100`, of `renderer_demo` and of `render_features_demo`, release, 1920x1080.
- [x] Spike 1, point lights: a hacked local build that draws the level's casters into 15 x 6 tiles of 512 every frame. Record GPU and CPU time, triangles, and how many tiles a crowd of 7 and of 100 moving enemies really changes per frame.
- [x] Spike 2, depth format: 16-bit against 32-bit for a 14 m point light and an 80 m cascade: pictures, GPU time, memory.
- [x] Spike 3, the shader: `SampleCmpLevelZero` on a depth texture through `slangc` to SPIR-V and to Metal source; read the Metal source for a depth texture type and a compare call. Write down the spelling that works.
- [x] Write the results into the design spec. If all changed tiles together miss the 2 ms target in spike 1, stop and bring the choice to the user.

**Done:** The spec holds the three results, and the later day files agree with them.

## Record (2026-12-25, Linux)

- Results in the design spec, "Spike results". The 2 ms target holds: 0.61 ms for all 90 tiles, 0.74 ms with 102 enemies. No choice had to go to the user.
- Two later days changed: Day 650 (a 16-bit depth format, clearing one tile, `DepthTexture2D`) and Day 657 (find what moves in a still level).
- No code was committed, so there was no code review.
