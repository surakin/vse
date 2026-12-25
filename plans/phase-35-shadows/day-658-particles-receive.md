# Phase 35 / Day 658 — Particles in the Shade

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 657.

Smoke in a dark corner must not glow.

## Tasks

- [ ] The lit particle's vertex shader compares its centre against the sun's cascades and against the point lights it already uses; lit trails and meshes stay unlit as today.
- [ ] `ParticleLighting` carries the shadow data from the scene's frame; `MakeParticleLighting` picks the same lights as before.
- [ ] A program that draws particles by its own hook gets the data through the compose context.
- [ ] Particles cast nothing: said in the guide.
- [ ] Tests: a puff crossing a shadow's edge darkens; the CPU and the GPU simulators give the same picture; an effect without `lit` is byte for byte unchanged.
- [ ] Remove the shadows part of the lit particles entry in `KNOWN-ISSUES.md`.

**Done:** Lit particles take the shadow of the place they are in.
