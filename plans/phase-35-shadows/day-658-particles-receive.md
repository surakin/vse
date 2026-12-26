# Phase 35 / Day 658 — Particles in the Shade

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 657.

Smoke in a dark corner must not glow.

## Tasks

- [x] The lit particle's vertex shader compares its centre against the sun's cascades and against the point lights it already uses; lit trails and meshes stay unlit as today.
- [x] `ParticleLighting` carries the shadow data from the scene's frame; `MakeParticleLighting` picks the same lights as before.
- [x] A program that draws particles by its own hook gets the data through the compose context.
- [x] Particles cast nothing: said in the guide.
- [x] Tests: a puff crossing a shadow's edge darkens; the CPU and the GPU simulators give the same picture; an effect without `lit` is byte for byte unchanged.
- [x] Remove the shadows part of the lit particles entry in `KNOWN-ISSUES.md`.

**Done:** Lit particles take the shadow of the place they are in.

## Outcome

- The data reaches the pass in the targets the hook is given (`GBufferTargets::shadows`), so no host changed: `ParticleLighting` only keeps each light's scene slot.
- The comparison is at the particle's centre, moved toward the light by the view's normal offset. The sun's cascade is picked by the centre's distance along the camera's forward.
- The four lit particle modules are minted for SPIR-V only; the unlit ones are byte for byte as before. Direct3D 12 and Metal draw lit particles without shadows until Days 664 and 665.
- Tests: a puff under a board against one in the open, for the sun and a point light; CPU and GPU simulators give the same pixels; an unlit particle is the same with shadows on and off (whole pictures). A puff is compared at its centre, so it darkens as a whole when its centre crosses a shadow's edge; the test has one under the board and one in the open, none straddling.

Affected tests `ran 5721 of 5924 tests (phases: all; flavors: plain; ...)`, asan `ran 4879 of 5055`: the failures are the minted DXIL and Metal modules (until Days 664 and 665) and, in the plain run, the known flaky `engine_c_scene`, which passed alone; gates and docs pass.

## Post-implementation code review

`/code-review high` on the day's changes: 6 findings, all fixed.

1. A centre beside a cascade's picture took the edge texel's shadow: the particle shader treats it as lit (no test: it needs a centre outside the sun's map with a caster on the map's edge).
2. The old Direct3D 12 lit shaders' block is smaller than the new one: the binding's stride is theirs where shadows are not minted.
3. `KNOWN-ISSUES.md` names the stale modules of each test.
4. `STATUS.md` entry and the run's lines added.
5. The pass no longer keeps the frame's list of shadowed lights past `AddToGraph`.
6. The tests compare whole pictures; the Outcome says what is not covered.
