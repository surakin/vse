# Phase 33 / Day 614 — Motion Vectors: Skinned Objects and the Particle Mask

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 613.

Skinned meshes need last frame's joints. Particles write no motion.

## Tasks

- [ ] Keep the previous frame's joint palette of each skinned object (a second region of the frame's palette, counted in `joint_palette_bytes`; say in the setting's text that `taa` doubles the need).
- [ ] A palette that did not fit, or a new object, gives object motion only.
- [ ] Morphed objects use the current morphed positions for both frames (documented limit).
- [ ] If Day 609 asked for it: the particle pass writes coverage into an `R8` reactive mask (a second colour target of the pass); else record that no mask is built.
- [ ] Tests: a two-joint bone turned between frames gives the expected motion at its tip within 1/10 pixel; an unchanged pose gives 0; a palette overflow does not read out of bounds (asan).
- [ ] `KNOWN-ISSUES.md`: morph motion, instances moved within a set, particles.

**Done:** Skinned objects have motion, and the limits are written down.

## Post-implementation code review

(To be filled in when the day is done.)
