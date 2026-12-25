# Phase 31 / Day 577 — RHI: Indirect Draws and Dispatches

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Day 569 (Spike 2), Phase 4 (the RHI), Phase 8 (reset).

The GPU simulator needs the GPU to decide how much work follows (the particles a sub-emitter spawns on a death, the survivors of a sort, the draw count). The RHI has no indirect command yet. This day adds it on Vulkan and the null device; Direct3D 12 and Metal follow on the user's days.

## Tasks

- [x] `CommandList::DrawIndexedIndirect(buffer, offset, draw_count, stride)`, `DrawIndirect` and `DispatchIndirect(buffer, offset)` with the argument structs (`IndirectDrawArgs`, `IndirectDrawIndexedArgs`, `IndirectDispatchArgs`) laid out like the three APIs agree on; a buffer usage flag `Indirect`; the barrier usage `IndirectArgument` for the transition from a dispatch that wrote the arguments.
- [x] `DeviceCaps`: `indirect_draw`, `indirect_dispatch`, `multi_draw_indirect` (draw counts above one), `max_draw_indirect_count`; reported by Vulkan from the core features, by the null device as supported and recorded, and (stubs, off) by Direct3D 12 and Metal until their days.
- [x] The Vulkan implementation (`vkCmdDrawIndirect`, `vkCmdDrawIndexedIndirect`, `vkCmdDispatchIndirect`, the pipeline-stage and access masks in `vk_barrier.cpp`), the null device's recorder with the arguments validated (a count over the limit is refused by value), and `docs/guide/rhi.md` ("Compute" and a new "Indirect work" section; the `ShaderWrite` to `IndirectArgument` row of the barrier table).
- [x] Tests (`tests/rhi/indirect_test.cpp`): a compute pass writes the draw arguments, an indirect draw renders a coloured quad count read back from the image; an indirect dispatch fills a buffer with a count computed by an earlier dispatch; a zero count draws nothing; the argument struct sizes are pinned; validation layers on, no error; a device reset keeps working.
- [x] Shaders: SPIR-V minted; the DXIL and Metal outputs come on the Windows and macOS days.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Indirect draws and dispatches work on Vulkan and the null device, tested by readback, documented, with the capability reported.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- If Spike 2 found the ring-buffer storage enough and sub-emitters could be handled without it, this day still lands (it is small and the feature-parity project's GPU-driven work needs it), but Day 590 may then keep the GPU sub-emitters out of scope; the spec records the decision.

## Post-implementation code review

`/code-review high`: 6 findings.

- Fixed: `CheckIndirectBuffer` returns false for a stale handle and the call is skipped (no null `VkBuffer` recorded); the null device names each refusal (unsupported, no multi-draw, over the limit); the Direct3D 12 texture barrier refuses `IndirectArgument`; the `DrawIndexedIndirect` doc comment is reworded; STATUS.md and this file.
- Declined: the null device's default caps stay "supported" (the tests need it, and the doc of `NullDeviceOptions` now says code checks `Caps()` first, because Direct3D 12 and Metal report it unsupported until their days).
- Not done in this day: the device-reset test of the indirect calls (no device reset call exists in the RHI; it is in `KNOWN-ISSUES.md` for Day 578), DXIL and Metal outputs of `indirect_args.comp` (the Windows and macOS days).

Runs: plain `ran 783 of 5483 tests (phases: 3 4 5 6 31; flavors: plain; ...)`, asan `ran 703 of 4540`, tsan `ran 423 of 4165`, `-L docs` 13 of 13; 0 failed (reduced); GCC non-unity clean.
