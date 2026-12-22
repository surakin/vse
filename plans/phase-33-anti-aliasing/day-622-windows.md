# Phase 33 / Day 622 — Windows: Direct3D 12 (the user's PC)

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 621.

The DXIL of every new shader is minted here, and Direct3D 12 gains sample counts.

## Tasks

- [x] Mint DXIL for every new and changed shader; `shaders_check` passes.
- [x] Direct3D 12: `sample_counts` from `CheckFeatureSupport`, multisampled textures, views and pipelines.
- [x] Direct3D 12 timestamp queries (Day 610's interface): a query heap, `ResolveQueryData` into a readback buffer, the timestamp frequency.
- [x] Build MSVC and clang-cl, unity on and off; the phase's tests and demos on Direct3D 12 and Vulkan under all six methods, debug layer clean.
- [x] Direct3D 12 reference images; the Vulkan references compared. No new images: Direct3D 12 matches the existing four within their tolerance (mean difference 0.0003 or less against 0.003), checked by the new `particles_demo_{taa,smaa,msaa}_d3d12` tests.
- [x] Record the runs; also Phase 32's waiting full run (`KNOWN-ISSUES.md`).

**Done:** The phase passes on Windows, or what does not is in `KNOWN-ISSUES.md`.

## Post-implementation code review

`/code-review high` on the day's changes: 4 findings.

1. **Fixed:** Direct3D 12 `ReadTimestamps` compared with the raw fence value, which is all ones on a removed device, so unfinished queries read as valid. No test (a removed device cannot be injected into the fence's value).
2. **Fixed:** no test read timestamps on a real Direct3D 12 device. `tests/rhi/query_gpu_test.cpp` runs on every GPU backend.
3. **Fixed:** a stale "SPIR-V only" comment in `particle_pass.h`.
4. **Recorded, not fixed** (`KNOWN-ISSUES.md`): one intermittent debug layer error on the glyph atlas upload in `ui_demo`; uploads were not changed.

The new test then found a Vulkan bug from Day 610: `ReadTimestamps` asked the driver about a query recorded but not yet submitted, a validation error. A query is now readable only after its list's submission. The test fails without the fix.

## Runs (2026-12-22, the Windows PC)

- Builds: MSVC and clang-cl, unity on and off: 0 failed.
- Full run, MSVC plain and asan, without the reset-loop test and the window tests: `ran 9850 of 10021 tests (phases: all; flavors: all; display: excluded; crash tests: included; soak: included) in 872 s`: 9748 passed, 98 skipped, 4 failed, all asan (three `net_tests_sockets` cases and `engine_c_runtime_asan`), each passing when run alone.
- Full run, clang-cl: `ran 5238 of 5338 tests (... flavors: plain ...) in 289 s`: 5188 passed, 49 skipped, 1 failed (the new timestamp test, before the Vulkan fix).
- After the fixes: `-L phase33$` 21 of 21 and `-R 'Timestamp|docs_check|test_phase_labels|metallib|shaders_check'` 18 of 18 on both compilers; MSVC asan `-L 'phase(4|33)$'` `ran 240 of 4651 tests`, all passed; `-L docs` 11 of 11.
- The eight rendering demos, headless with validation, under all six methods on Direct3D 12 and Vulkan (96 runs): no message but the one error of finding 4.
