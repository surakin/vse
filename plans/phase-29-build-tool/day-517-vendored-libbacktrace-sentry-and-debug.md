# Phase 29 / Day 517 — libbacktrace, sentry-native with Breakpad, and the Crash Layer

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 516.

The two vendored libraries with platform-dependent source sets and configure-time checks, and with them `foundation/debug`.

## Tasks

- [ ] `third_party/libbacktrace/build.conf`: the file set per platform (`elf.c` on Linux, `macho.c` on macOS; not built on Windows), `config.h` and `backtrace-supported.h` as committed per-platform files (generated once from today's CMake configure on each machine, recorded in `VENDORED.md`), its defines.
- [ ] `third_party/sentry_native/build.conf`: sentry core with the `none` transport, the Breakpad backend and its client sources per platform (Linux, macOS, Windows), libunwind on Linux (its about 32 configure checks and its 2 generated headers become committed per-platform files), the defines and include directories of today's `CMakeLists.txt` (1,194 lines read for what they actually select); every configuration-time check it makes becomes a fixed choice in the build file, listed with the reason.
- [ ] `foundation/debug` builds under `vsebuild` (plain, asan, tsan); the comparison is clean for the three libraries.
- [ ] The debug tests' executables (`tests/debug`, 9 programs today: the Catch2 tests, the checks-off and no-dSYM variants as `[variant]` sections of `tests/debug/build.conf`, the universal program, the crash children) link under `vsebuild`; a crash child run by hand writes its minidump and report as under CMake.
- [ ] The `debug` gate (only two implementation files include the libraries' headers) still passes; `ARCHITECTURE.md` unchanged.
- [ ] The remaining configure checks become fixed per-platform choices, each listed in `VENDORED.md` with the platform's answer: Breakpad's `getcontext`, sentry's `copy_file_range`, `sizeof(long)` and 64-bit atomics (inventory tools A).
- [ ] `self_host_check` builds the tool in a unity tree (Day 514 built it in a `--unity off` tree, because a unity object of `debug` carries the crash layer).
- [ ] `/STACK:8388608` for `debug_tests` on Windows, from its build file (moved from Day 514).
- [ ] The `build.conf` of `tests/debug` (its 9 executables, the checks-off and no-dSYM variants) and of the other directories whose tests need the crash layer (moved here from Day 509).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** libbacktrace and sentry-native build from build files with commands equal to CMake's, and the crash layer and its test programs build and work under `vsebuild`.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
