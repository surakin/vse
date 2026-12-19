# Phase 31 / Day 593 — macOS: Metal for the Phase's Features (the user's day)

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 569-591.

As the Windows day, on the Mac: the Metal shaders, the indirect commands on Metal, the arm64 and x86-64 trees.

## Tasks

- [ ] Pull, `./bootstrap.sh`, `vsebuild configure macos-clang-x86_64` and `macos-clang-arm64`, build the phase's targets in both unity modes.
- [ ] Mint the `.metallib` outputs for the phase's shaders (`tools/metal_mint`, the interim route of the Mac days) and commit them; the layout rule (a block written by the CPU lays out the same in Metal as in std140) holds for the spawn record, the control buffer and the collider array.
- [ ] Implement the indirect commands for Metal (`drawPrimitives:indirectBuffer:`, `dispatchThreadgroupsWithIndirectBuffer:`, the `indirect` capability) and run `tests/rhi/indirect_test.cpp` with the Metal validation switches on.
- [ ] Run `scripts/test-phase.sh --affected` (plain): the x86-64 tree's pinned CPU hashes equal Linux's; the arm64 hashes are compared and a difference is recorded as a fact in `KNOWN-ISSUES.md` (the rule guarantees x86-64 only, as physics does); the GPU oracle tests on the Apple GPU within the tolerance, the largest differences recorded.
- [ ] The demo window with Metal and the screenshot test (the Mac's console unlocked; no sanitizer runs, per the standing rule).
- [ ] Record the `ran X of Y` lines; commit and push.

**Done:** The phase builds in both unity modes on both architectures, the x86-64 hashes equal Linux's and the Metal GPU path holds its tolerance.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- No sanitizer runs and no script demo on the Mac (standing rules).

## Post-implementation code review

(To be filled in when the day is done.)
