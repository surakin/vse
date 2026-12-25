# Phase 35 / Day 646 — Depth Bias and Depth Clamp in the RHI

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 645.

The two pieces of pipeline state the RHI lacks.

## Tasks

- [ ] `GraphicsPipelineDesc::depth_bias` (constant), `depth_bias_slope` and `depth_clamp`; `Validate` refuses a bias or a clamp without a depth format and a value that is not finite.
- [ ] `DeviceCaps::depth_clamp`; a pipeline that asks for it where it is missing fails to be created with a message.
- [ ] Vulkan: the feature is enabled when the device has it; the pipeline state; the pipeline cache key covers all three fields. Null device: the same checks.
- [ ] Direct3D 12 and Metal: the code is written here (`DepthBias`, `DepthClipEnable`, `setDepthBias`, `setDepthClipMode`), compiled as far as `cross_syntax_check` goes, and run on Days 664 and 665.
- [ ] Tests on a GPU: a plane drawn at the same depth passes or fails by its bias; geometry in front of the near plane is kept with the clamp and cut without it.
- [ ] Reference and `docs/guide/rhi.md`.

**Done:** Both states work on Vulkan with validation silent, and every existing pipeline is unchanged.
