# Phase 30 / Day 566 — Windows: Navigation on the PC (the user's day)

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-565.

The module is portable and CPU-only, so the day is a verification: the same blob bytes, the same hashes.

## Tasks

- [x] Pull, `bootstrap.ps1`, `vsebuild configure windows-msvc` and `windows-clang-cl`, build the phase's targets (both unity modes), and fix what MSVC and clang-cl say (warnings are errors; `/W4 /WX`).
- [x] Run the phase's tests with `scripts/test-phase.sh --affected` (plain and asan): the golden blob hash of Day 549, the crowd and demo state hashes at 1 to 16 threads must equal Linux's; a difference is a determinism bug found, filed in `KNOWN-ISSUES.md` and fixed, not tolerated. (`-L phase30` for plain and asan; in place of `--affected`, the whole plain suite was run the same day, see Results)
- [x] Window test of the demo (Win32) and the screenshot test; the debug draw on Direct3D 12 and Vulkan.
- [x] Record the final `ran X of Y` line in this file; the GitHub CI Windows job passing is a check, not the day.
- [x] `STATUS.md` and `KNOWN-ISSUES.md`, commit and push.

**Done:** The phase builds clean with both Windows compilers and every golden hash equals Linux's.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high` on the MSVC fix: no code findings; three record errors, all fixed here (the screenshot test was recorded as not run; the closing entry of `KNOWN-ISSUES.md` still said Day 566 had not been run; the test task above did not say that only `-L phase30` had run).

## Results (the PC, 2026-12-18)

- **MSVC did not build the module** (clang-cl did): about 90 C4267 `size_t` to `u32` conversions in `engine/navigation`, `engine/engine_c/nav_api.cpp`, `game/navigation_demo` and `tests/navigation`, two C4244 (`u32` to `u8`, `filter.agent_type`) and two C4459 (`kDx`/`kDz` in `RelinkAround` hid the globals of `nav_compact.cpp`, renamed `kSlotDx`/`kSlotDz`). Fixed with `static_cast<u32>(...)`, as `engine/physics` does. Built clean: MSVC (plain and asan) unity on and off, clang-cl unity on and off.
- `vsebuild test --flavor all -L phase30` on MSVC: `ran 512 of 9384 tests (phases: 30; flavors: all; display: excluded; crash tests: excluded; soak: excluded) in 58 s`, 512 passed, 0 failed. clang-cl plain: `ran 257 of 5001 tests (phases: 30; flavors: plain; ...) in 15 s`, all passed. The pinned blob and state hashes are in these tests, so they equal Linux's.
- The demo (`--frames 150`, offscreen and in a window, `--rhi dx12` and `--rhi vulkan`, AMD Radeon 860M, no input sent): all four exit 0; the two pictures show the level, the mesh outline, the door and 208 agents and look the same; no warning or validation message in the logs (the D3D12 runs say validation is on; the Vulkan log does not say). The offscreen test `navigation_demo_screenshot` had already run within `-L phase30`. Nobody watched the window.
- The whole plain suite on MSVC (`--all --no-display`, without the reset loop, `--timeout 120`): `ran 4930 of 5034 tests (phases: all; flavors: plain; display: excluded; crash tests: included; soak: included) in 331 s`, 4869 passed, 57 skipped, 1 failed, 3 timed out. All four passed one at a time (`ran 5 of 5034`, 5 passed): see `KNOWN-ISSUES.md`.
- `vsebuild clean` left 891 compile `.pdb` files (561 MB) and the import `.lib` beside exporting programs on MSVC. Fixed: the list it removes is now `CleanCandidates` in `tools/vsebuild/rules/plan`, with a test that fails without the fix; after a clean nothing built that day is left, and the tree rebuilds. `-L phase29` (all flavors): `ran 403 of 9386`, 403 passed; the tool also builds with clang-cl and with unity off. A `/code-review` of this fix was not run.
