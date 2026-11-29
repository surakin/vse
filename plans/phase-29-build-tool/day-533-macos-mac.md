# Phase 29 / Day 533 — macOS: `vsebuild` on the Mac

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 532.

Build and run everything on the Apple silicon Mac with `vsebuild`, both architectures.

## Tasks

- [ ] Before switching anything: the CMake baseline numbers for `macos-clang-arm64` (and `macos-clang-x86_64`), recorded in the spec.
- [ ] `bootstrap.sh` with the Command Line Tools' clang (no Xcode); discovery of the SDK; `clang-format` from MacPorts unaffected.
- [ ] `macos-clang-arm64` (native) and `macos-clang-x86_64` (under Rosetta 2) built, unity on and off: Objective-C++ with ARC, the frameworks, the Metal backend, the committed `.metallib` files (and `tools/metal_mint` as a step where the CMake build has one), dSYM (`--dsym`) and split debug info, `@rpath` and the install name of the shared library; LuaJIT's host steps for the x86-64 build run as host programs of the right architecture (the cross shape of Day 518).
- [ ] `--compile-only` for the architecture that cannot run (proven by configuring as an Intel Mac would: arm64 compile-only from an x86-64 tool, as the preset does today).
- [ ] `vsebuild compare-cmake` clean for both architectures (unity off); the test lists equal to ctest's; the tests run with the Metal validation environment of today (`MTL_DEBUG_LAYER=1 ...`), plain flavor (the user's standing choice for the Mac: no sanitizer runs there), the script demo's tests left out (`feedback_mac_skip_script_demo`); results the same as the CMake run's; window tests with the console unlocked.
- [ ] Build clean; the day's `ran X of Y` lines recorded for both systems; `/code-review high` on the Mac-side diff; `STATUS.md` and `KNOWN-ISSUES.md` current; commit and push.

**Done:** On the Mac, both architectures build under `vsebuild`, the comparison is clean, and the tests give the same results as under CMake.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
