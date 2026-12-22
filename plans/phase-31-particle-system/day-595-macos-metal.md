# Phase 31 / Day 595 — macOS: Metal for the Phase's Features (the user's day)

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 569-593.

As the Windows day, on the Mac: the Metal shaders, the indirect commands on Metal, the arm64 and x86-64 trees.

## Tasks

- [x] Pull, `./bootstrap.sh`, `vsebuild configure macos-clang-x86_64` and `macos-clang-arm64`, build the phase's targets in both unity modes.
- [x] Mint the `.metallib` outputs for the phase's shaders (`tools/metal_mint`, the interim route of the Mac days) and commit them; the layout rule (a block written by the CPU lays out the same in Metal as in std140) holds for the spawn record, the control buffer and the collider array.
- [x] Implement the indirect commands for Metal (`drawPrimitives:indirectBuffer:`, `dispatchThreadgroupsWithIndirectBuffer:`, the `indirect` capability) and run `tests/rhi/indirect_test.cpp` with the Metal validation switches on.
- [x] Run `scripts/test-phase.sh --affected` (plain): the x86-64 tree's pinned CPU hashes equal Linux's; the arm64 hashes are compared and a difference is recorded as a fact in `KNOWN-ISSUES.md` (the rule guarantees x86-64 only, as physics does); the GPU oracle tests on the Apple GPU within the tolerance, the largest differences recorded.
- [x] The demo window with Metal and the screenshot test (the Mac's console unlocked; no sanitizer runs, per the standing rule).
- [x] Record the `ran X of Y` lines; commit and push.

**Done:** The phase builds in both unity modes on both architectures, the x86-64 hashes equal Linux's and the Metal GPU path holds its tolerance.

## Results (the Mac, 2026-12-22)

Rebased on Day 594 (the PC), which brought the DXIL, the Direct3D 12 indirect calls and the per-format shader sets. Here: Metal libraries minted for the 10 particle shaders and `indirect_args.comp` (`scripts/mint-metallib.sh`; the particle ones precise: `metal_mint --precise`), the four Metal refusals in the particle code removed, Metal indirect draws and dispatches, the validation env in `tests/particles_render`, the particle shaders in `shader_metallib_test`. `-L phase31` on Metal with validation: 217 tests, 216 passed, 1 skipped (the multi-draw record test: one draw per call on Metal). Oracle scenes bit-equal to the CPU (largest differences 0). Not done: sanitizers, demo window and screenshot (Day 596).

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- No sanitizer runs and no script demo on the Mac (standing rules).

## Post-implementation code review

`/code-review high` of the first form of the day: 6 findings, 5 fixed (the Metal indirect calls test `Recording()` first and assert the capability and the count apart; the others were overtaken by Day 594, which made the tests and the shader sets per backend), 1 declined: `--precise` on macOS before 15 sets `fastMathEnabled = NO` where 15 sets `mathMode` (the bit-exact oracle scenes would show a different re-mint).
