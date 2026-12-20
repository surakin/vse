# Phase 31 / Day 593 — Windows: Direct3D 12 for the Phase's Features (the user's day)

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 569-592.

The compute simulation, the draw pass and the indirect commands on the PC: the shaders' DXIL, the D3D12 indirect implementation, the oracle tolerance and the closing set.

## Tasks

- [ ] Pull, `bootstrap.ps1`, `vsebuild configure windows-msvc` and `windows-clang-cl`, build the phase's targets in both unity modes, and fix what MSVC and clang-cl say (warnings are errors; `/W4 /WX`).
- [ ] Mint the DXIL for the phase's shaders (`particles_sim`, the sort, the sub-emitter spawn pass, `particle.vert` and `particle.frag` with their permutations) and commit the `*.dxil.inc` and `*.refl.inc` outputs.
- [ ] Implement `DrawIndirect`, `DrawIndexedIndirect` and `DispatchIndirect` for Direct3D 12 (command signatures, the argument buffer state `INDIRECT_ARGUMENT`, the capability flags turned on) and run `tests/rhi/indirect_test.cpp` there.
- [ ] Run `scripts/test-phase.sh --affected` (plain and asan) and `-L phase31`: the CPU reference hashes (the pinned ones of Days 572-576) must equal Linux's; a difference is a determinism bug found, filed in `KNOWN-ISSUES.md` and fixed, not tolerated. The GPU oracle tests (Days 579-581) run on the Direct3D 12 device against the CPU reference within the tolerance; record the largest differences per vendor (the PC's GPU) and whether the tolerance holds.
- [ ] Window test of the demo (Win32) with Vulkan and Direct3D 12 and the screenshot test; the device reset test of the particle pass; the simulator switch.
- [ ] Record the final `ran X of Y` line in this file; `STATUS.md` and `KNOWN-ISSUES.md`, commit and push.

**Done:** The phase builds clean with both Windows compilers, the DXIL and the D3D12 indirect commands exist, the CPU hashes equal Linux's and the GPU path holds its tolerance.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- The GitHub CI Windows job passing is a check, not the day.

## Post-implementation code review

(To be filled in when the day is done.)
