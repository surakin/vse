# Phase 33 / Day 615 — Motion Vectors: Skinned Objects and the Particle Mask

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 614.

Skinned meshes need last frame's joints. Particles write no motion.

## Tasks

- [x] Keep the previous frame's joint palette of each skinned object (a second region of the frame's palette, counted in `joint_palette_bytes`; say in the setting's text that `taa` doubles the need).
- [x] A palette that did not fit, or a new object, gives object motion only.
- [x] Morphed objects use the current morphed positions for both frames (documented limit).
- [x] The particle pass writes coverage into an `R8` reactive mask, a second colour target of the pass under `taa` (Day 609: without it rain nearly vanishes).
- [x] Tests: a two-joint bone turned between frames gives the expected motion at its tip within 1/10 pixel; an unchanged pose gives 0; a palette overflow does not read out of bounds (asan).
- [x] `KNOWN-ISSUES.md`: morph motion, instances moved within a set, particles.

**Done:** Skinned objects have motion, and the limits are written down.

## Post-implementation code review

Built 2026-12-22. The previous palette is written after every current one, so it cannot push an object out of the palette; the history keeps a CPU copy of each drawn skinned object's palette, since the scene's matrices change in place. The mask is `GBufferTargets::reactive`, cleared by the scene frame and written by the particle pass with `particle_reactive` and `particle_lit_reactive` (both targets share one blend state, so no independent blending is needed).

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. Code review (high, with the other of Days 615-616): eight findings, all fixed with Day 617 and listed in its day file.
