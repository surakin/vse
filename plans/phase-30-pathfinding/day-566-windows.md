# Phase 30 / Day 566 — Windows: Navigation on the PC (the user's day)

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-565.

The module is portable and CPU-only, so the day is a verification: the same blob bytes, the same hashes.

## Tasks

- [x] Pull, `bootstrap.ps1`, `vsebuild configure windows-msvc` and `windows-clang-cl`, build the phase's targets (both unity modes), and fix what MSVC and clang-cl say (warnings are errors; `/W4 /WX`).
- [x] Run the phase's tests with `scripts/test-phase.sh --affected` (plain and asan): the golden blob hash of Day 549, the crowd and demo state hashes at 1 to 16 threads must equal Linux's; a difference is a determinism bug found, filed in `KNOWN-ISSUES.md` and fixed, not tolerated.
- [ ] Window test of the demo (Win32) and the screenshot test; the debug draw on Direct3D 12 and Vulkan.
- [x] Record the final `ran X of Y` line in this file; the GitHub CI Windows job passing is a check, not the day.
- [x] `STATUS.md` and `KNOWN-ISSUES.md`, commit and push.

**Done:** The phase builds clean with both Windows compilers and every golden hash equals Linux's.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)

## Results (the PC, 2026-12-18)

- **MSVC did not build the module** (clang-cl did): about 90 C4267 `size_t` to `u32` conversions in `engine/navigation`, `engine/engine_c/nav_api.cpp`, `game/navigation_demo` and `tests/navigation`, two C4244 (`u32` to `u8`, `filter.agent_type`) and two C4459 (`kDx`/`kDz` in `RelinkAround` hid the globals of `nav_compact.cpp`, renamed `kSlotDx`/`kSlotDz`). Fixed with `static_cast<u32>(...)`, as `engine/physics` does. Built clean: MSVC (plain and asan) unity on and off, clang-cl unity on and off.
- `vsebuild test --flavor all -L phase30` on MSVC: `ran 512 of 9384 tests (phases: 30; flavors: all; display: excluded; crash tests: excluded; soak: excluded) in 58 s`, 512 passed, 0 failed. clang-cl plain: `ran 257 of 5001 tests (phases: 30; flavors: plain; ...) in 15 s`, all passed. The pinned blob and state hashes are in these tests, so they equal Linux's.
- **Not done:** the window test of the demo and the debug draw on Direct3D 12 and Vulkan (display tests are excluded on the PC, which takes no real input); the rest of the suite; no end-of-day code review (the diff is casts and two renames).
