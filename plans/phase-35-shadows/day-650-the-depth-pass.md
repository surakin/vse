# Phase 35 / Day 650 — The Depth Pass

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 649.

Draw rigid, opaque casters into a tile.

## Tasks

- [x] `shaders/shadow.vert.slang`: position only, the view's matrix as a push constant, the object record as in the G-buffer.
- [x] `Format::D16_UNorm` in the RHI, all four backends, at the end of the enum (minted reflection stores the older values); the shadow maps use it where the device has it, else 32-bit.
- [x] A tile is cleared by a triangle at depth 1 with the comparison `Always` inside its scissor: the RHI clears whole targets only.
- [x] `ShadowPass`: `Recreatable`, registered at the passes' tier, its pipelines per vertex layout, topology and cull mode, with the preset's bias; draws sorted by mesh.
- [x] A graph pass that draws a list of views into one depth texture, each with its viewport and scissor; tiles that are not drawn keep their contents.
- [x] Rigid meshes with and without vertex colours, strips, sub-ranges of a mesh (material slots).
- [x] Tests on Vulkan: a box in a tile gives the depths the CPU computes; nothing is written outside the tile; two tiles in one pass; a device reset in between; the resource counts return.
- [x] The pass has a name of its own in the GPU timings.

**Done:** A tile holds the right depths for rigid meshes, and survives a reset.

## Record (2026-12-25, Linux)

- `engine/renderer/shadow_pass.*` (`ShadowPass`, `ShadowTile`, `ShadowTarget`, `ShadowPassStats`, `ShadowMapFormat`), `shaders/shadow.vert.slang`, `Format::D16_UNorm`, `MaterialSystem::CullModeOf`.
- **A pipeline depends on the position's place in the vertex, not on the whole layout**: meshes with and without vertex colours share one when their stride agrees. The key also has the topology, strip restarts, the cull mode and whether depth is clamped (the sun's views).
- **The clearing triangle needs no shader of its own**: `fullscreen.vert` with a viewport from depth 1 to 1. It is only used when the texture's other contents are kept; a texture drawn whole is cleared by the load operation.
- One pass object draws one texture a frame. The sun's map and the lamps' atlas will be two objects, each with its own name in the GPU timings.
- **For Day 652: the constant bias is not the same size everywhere.** With `D16_UNorm` on an RTX 3060 a bias of 20 moved the depth by 40 steps of 1/65535, twice what `desc.h` promised; its text and the guide now say that a Vulkan driver may count in steps twice as large.
- Skinned and morphed casters are left out and counted (Day 653). `SceneFrame` does not use the pass yet (Day 651).
- Tests: 8 cases on the null device (`tests/renderer/shadow_pass_test.cpp`) and 3 on Vulkan (`tests/rhi/shadow_pass_gpu_test.cpp`), which compare each texel with a small rasterizer on the CPU, in both depth formats, in an orthographic and a perspective tile, before and after a device reset. 23 faults were planted in copies of the source: 21 are caught, three of them only after a test was added or made stricter; the other 2 (a scissor as large as the texture, where the viewport already clips to the tile, and `LessEqual` for `Less`) do not change the depths.
- Affected tests: plain `ran 715 of 5862 tests (phases: 3 4 5 6 35; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 67 s`, all passed; asan `ran 636 of 4993 tests (phases: 3 4 5 6 35; flavors: asan; ...)`, all passed; tsan `ran 354 of 4547 tests (phases: 3 4 5 6 35; flavors: tsan; ...)`, 353 passed and 1 skipped. `--all -L docs` 13 of 13. GCC with `--unity=off` builds clean.
- Not run: Windows and macOS (Days 664, 665; `KNOWN-ISSUES.md`).
- Pages touched: `docs/guide/renderer.md` ("The shadow depth pass", "Shadow views", "Shadow casters"), `docs/guide/rhi.md` (depth bias, Direct3D 12 depth textures), `docs/reference/`.

## Post-implementation code review

`/code-review high` on the day's diff: 2 important findings, both fixed.

- The tile's matrix was pushed once a tile, but the RHI sets push constants for the bound pipeline only, and the Direct3D 12 list forgets them at every pipeline change. It is pushed again after each change. No test covers it: Vulkan keeps the constants, so the picture there was right either way.
- A failed bind group for the object records stopped the program. The casters are now refused and counted, and the tiles still cleared; tested on the null device.
