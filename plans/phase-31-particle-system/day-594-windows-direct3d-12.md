# Phase 31 / Day 594 — Windows: Direct3D 12 for the Phase's Features (the user's day)

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 569-593.

The compute simulation, the draw pass and the indirect commands on the PC: the shaders' DXIL, the D3D12 indirect implementation, the oracle tolerance and the closing set.

## Tasks

- [x] Pull, `bootstrap.ps1`, `vsebuild configure windows-msvc` and `windows-clang-cl`, build the phase's targets in both unity modes, and fix what MSVC and clang-cl say (warnings are errors; `/W4 /WX`).
  - Done with the existing `build/bootstrap/vsebuild.exe` (`bootstrap.ps1` was not run again). MSVC plain and asan, MSVC `--unity=off`, clang-cl unity on and off build clean.
- [x] Mint the DXIL for the phase's shaders (`particles_sim`, the sort, the sub-emitter spawn pass, `particle.vert` and `particle.frag` with their permutations) and commit the `*.dxil.inc` and `*.refl.inc` outputs.
  - The `*.dxil.inc` of all eleven particle and indirect-argument shaders, by hand with `shader_mint` (vsebuild's shader steps mint no DXIL). The `particles_sim.comp` SPIR-V was minted again for the sizing-pass fix below.
- [x] Implement `DrawIndirect`, `DrawIndexedIndirect` and `DispatchIndirect` for Direct3D 12 (command signatures, the argument buffer state `INDIRECT_ARGUMENT`, the capability flags turned on) and run `tests/rhi/indirect_test.cpp` there.
  - Done; `tests/rhi/indirect_test.cpp` (renamed from `vulkan_indirect_test.cpp`) runs on both backends, with a two-record draw added.
- [x] Run `scripts/test-phase.sh --affected` (plain and asan) and `-L phase31`: the CPU reference hashes (the pinned ones of Days 572-576) must equal Linux's; a difference is a determinism bug found, filed in `KNOWN-ISSUES.md` and fixed, not tolerated. The GPU oracle tests (Days 579-581) run on the Direct3D 12 device against the CPU reference within the tolerance; record the largest differences per vendor (the PC's GPU) and whether the tolerance holds.
  - Run with `vsebuild test`. The pinned CPU hashes pass on MSVC. Largest GPU-CPU differences on the AMD Radeon 860M, the same on Vulkan and Direct3D 12 unless said: roots and divisions, position 9.9e-6, velocity 1.4e-6 (Direct3D 12: 2.1e-6), tolerance 1e-4; analytic collision, position 5.7e-6, velocity 1.4e-6, tolerance 1e-3; height field, position 8.3e-6, velocity 3.9e-5, tolerance 1e-3. The tolerance holds.
- [ ] Window test of the demo (Win32) with Vulkan and Direct3D 12 and the screenshot test; the device reset test of the particle pass; the simulator switch.
  - The device reset test of the particle pass and the simulator switch pass. There is no particle demo yet (Day 596), so no window or screenshot test was run.
- [x] Record the final `ran X of Y` line in this file; `STATUS.md` and `KNOWN-ISSUES.md`, commit and push.

**Done:** The phase builds clean with both Windows compilers, the DXIL and the D3D12 indirect commands exist, the CPU hashes equal Linux's and the GPU path holds its tolerance.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- The GitHub CI Windows job passing is a check, not the day.

## Post-implementation code review

Affected run (MSVC, plain and asan): `ran 9359 of 9826 tests (phases: all; flavors: all; display: excluded; crash tests: excluded; soak: excluded) in 697 s`, 9257 passed, 2 failed, 100 skipped; both failures passed 3 of 3 runs alone (`KNOWN-ISSUES.md`). After the later fixes: `ran 429 of 9828 tests` (phase31, all flavors, 429 passed), shaders and DXIL 58 of 58, docs 11 of 11; clang-cl phase31 `ran 217 of 5227 tests`, five runs, one failure in the first (the replay mismatch).

`/code-review high`: five findings.

1. The oracle tests needed the Vulkan SDK to compile: fixed (guard removed).
2. The replay after a reset differs at times on Direct3D 12: not fixed, in `KNOWN-ISSUES.md`.
3. The layout check did not compare the D3D12 build's scalar fields: fixed, with a test; it compares absolute offsets.
4. No multi-record indirect draw was tested: fixed (test added).
5. Reference docs and long comment lines: fixed.

Found by the test runs: the sub-emitter sizing pass (`particles_sim.comp`, `mode == 3`) had no `id.x == 0` guard, so all 64 threads of its group added to the child's running count (seen as 16 times the expected count on Direct3D 12, clang-cl build). Fixed; the existing sub-emitter tests are its check.
