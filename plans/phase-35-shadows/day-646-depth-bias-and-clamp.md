# Phase 35 / Day 646 — Depth Bias and Depth Clamp in the RHI

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 645.

The two pieces of pipeline state the RHI lacks.

## Tasks

- [x] `GraphicsPipelineDesc::depth_bias` (constant), `depth_bias_slope` and `depth_clamp`; `Validate` refuses a bias or a clamp without a depth format and a value that is not finite.
- [x] `DeviceCaps::depth_clamp`; a pipeline that asks for it where it is missing fails to be created with a message.
- [x] Vulkan: the feature is enabled when the device has it; the pipeline state; the pipeline cache key covers all three fields. Null device: the same checks.
- [x] Direct3D 12 and Metal: the code is written here (`DepthBias`, `DepthClipEnable`, `setDepthBias`, `setDepthClipMode`), compiled as far as `cross_syntax_check` goes, and run on Days 664 and 665.
- [x] Tests on a GPU: a plane drawn at the same depth passes or fails by its bias; geometry in front of the near plane is kept with the clamp and cut without it.
- [x] Reference and `docs/guide/rhi.md`.

**Done:** Both states work on Vulkan with validation silent, and every existing pipeline is unchanged.

## Record (2026-12-25, Linux)

- Vulkan and the null device: `tests/rhi/depth_state_test.cpp` and the validation cases in `tests/rhi/types_test.cpp`, in the plain, asan and tsan flavors. `depth_bias` is an integer because Direct3D 12's is.
- Direct3D 12 and Metal are written, not run (Days 664 and 665; `KNOWN-ISSUES.md`).
- Affected tests, plain: `ran 679 of 5820 tests (phases: 3 4 5 6 35; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 58 s`, 676 passed; the 3 failures (this phase had no `flavors` line in `tests/phases.txt`, and three design pages were not linked from `docs/README.md`) were fixed and pass in a rerun. GCC with `--unity=off` builds clean.
- Existing pipelines are unchanged: the golden and screenshot tests and `cross_syntax_check`, `ran 58 of 5822 tests` with `--jobs 8`, all passed (with more jobs the GPU runs out of memory, `KNOWN-ISSUES.md`).
- Pages touched: `docs/guide/rhi.md`, `docs/README.md`, `docs/reference/`.

## Post-implementation code review

`/code-review high` on the day's diff: no important issues.
