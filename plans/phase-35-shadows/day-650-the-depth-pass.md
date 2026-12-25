# Phase 35 / Day 650 — The Depth Pass

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 649.

Draw rigid, opaque casters into a tile.

## Tasks

- [ ] `shaders/shadow.vert.slang`: position only, the view's matrix as a push constant, the object record as in the G-buffer.
- [ ] `Format::D16_UNorm` in the RHI, all four backends, at the end of the enum (minted reflection stores the older values); the shadow maps use it where the device has it, else 32-bit.
- [ ] A tile is cleared by a triangle at depth 1 with the comparison `Always` inside its scissor: the RHI clears whole targets only.
- [ ] `ShadowPass`: `Recreatable`, registered at the passes' tier, its pipelines per vertex layout, topology and cull mode, with the preset's bias; draws sorted by mesh.
- [ ] A graph pass that draws a list of views into one depth texture, each with its viewport and scissor; tiles that are not drawn keep their contents.
- [ ] Rigid meshes with and without vertex colours, strips, sub-ranges of a mesh (material slots).
- [ ] Tests on Vulkan: a box in a tile gives the depths the CPU computes; nothing is written outside the tile; two tiles in one pass; a device reset in between; the resource counts return.
- [ ] The pass has a name of its own in the GPU timings.

**Done:** A tile holds the right depths for rigid meshes, and survives a reset.
