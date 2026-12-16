# Phase 30 / Day 566 — Windows: Navigation on the PC (the user's day)

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-565.

The module is portable and CPU-only, so the day is a verification: the same blob bytes, the same hashes.

## Tasks

- [ ] Pull, `bootstrap.ps1`, `vsebuild configure windows-msvc` and `windows-clang-cl`, build the phase's targets (both unity modes), and fix what MSVC and clang-cl say (warnings are errors; `/W4 /WX`).
- [ ] Run the phase's tests with `scripts/test-phase.sh --affected` (plain and asan): the golden blob hash of Day 549, the crowd and demo state hashes at 1 to 16 threads must equal Linux's; a difference is a determinism bug found, filed in `KNOWN-ISSUES.md` and fixed, not tolerated.
- [ ] Window test of the demo (Win32) and the screenshot test; the debug draw on Direct3D 12 and Vulkan.
- [ ] Record the final `ran X of Y` line in this file; the GitHub CI Windows job passing is a check, not the day.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md`, commit and push.

**Done:** The phase builds clean with both Windows compilers and every golden hash equals Linux's.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
