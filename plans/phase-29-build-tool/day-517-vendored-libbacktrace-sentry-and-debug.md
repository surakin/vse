# Phase 29 / Day 517 — libbacktrace, sentry-native with Breakpad, and the Crash Layer

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 516.

The two vendored libraries with platform-dependent source sets and configure-time checks, and with them `foundation/debug`.

## Tasks

- [x] `third_party/libbacktrace/build.conf`: the file set per platform (`elf.c` on Linux, `macho.c` on macOS; not built on Windows), `config.h` and `backtrace-supported.h` as committed per-platform files (generated once from today's CMake configure on each machine, recorded in `VENDORED.md`), its defines.
- [x] `third_party/sentry_native/build.conf`: sentry core with the `none` transport, the Breakpad backend and its client sources per platform (Linux, macOS, Windows), libunwind on Linux (its about 32 configure checks and its 2 generated headers become committed per-platform files), the defines and include directories of today's `CMakeLists.txt` (1,194 lines read for what they actually select); every configuration-time check it makes becomes a fixed choice in the build file, listed with the reason.
- [x] `foundation/debug` builds under `vsebuild` (plain, asan, tsan); the comparison is clean for the three libraries.
- [x] The debug tests' executables (`tests/debug`, 9 programs today: the Catch2 tests, the checks-off and no-dSYM variants as `[variant]` sections of `tests/debug/build.conf`, the universal program, the crash children) link under `vsebuild`; a crash child run by hand writes its minidump and report as under CMake.
- [x] The `debug` gate (only two implementation files include the libraries' headers) still passes; `ARCHITECTURE.md` unchanged.
- [x] The remaining configure checks become fixed per-platform choices, each listed in `VENDORED.md` with the platform's answer: Breakpad's `getcontext`, sentry's `copy_file_range`, `sizeof(long)` and 64-bit atomics (inventory tools A).
- [x] `self_host_check` builds the tool in a unity tree (Day 514 built it in a `--unity off` tree, because a unity object of `debug` carries the crash layer).
- [x] `/STACK:8388608` for `debug_tests` on Windows, from its build file (moved from Day 514).
- [x] The `build.conf` of `tests/debug` (its 9 executables, the checks-off and no-dSYM variants) and of the other directories whose tests need the crash layer (moved here from Day 509).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** libbacktrace and sentry-native build from build files with commands equal to CMake's, and the crash layer and its test programs build and work under `vsebuild`.

## Notes

- Done 2026-12-01 on Linux. The tool gained `private_links` (a library's headers and defines reach only the target that names it), `linux_`/`windows_`/`macos_` prefixes on the list keys, `plain_`/`asan_`/`tsan_` prefixes on `defines` and `options`, `link_options`, option prefixes `c:`/`cxx:`/`gcc:`/`notgcc:`, a target's own C++ standard replacing the default, `.S` and `.cc` sources, the `rt`, `pthread`, `shlwapi` and `version` probes, and keep-last deduplication of system libraries. `tests/debug/build.conf` makes `debug_tests`, `debug_checks_off_tests`, `debug_alloc_tests` and `debug_test_plugin` as variants; `tests/foundation_sanitized/build.conf` links `log`. The crash-report cases (`[crashreport]`) give the same assertions under vsebuild and CMake in plain, asan and tsan. `compare_cmake_check`: 1176 compiles and 37 links, 2262 listed differences, 0 not listed, 0 stale, on four trees. `self_host_check` now builds in a unity tree. Other-platform state: `KNOWN-ISSUES.md`.
- Scoped runs: plain `ran 4796 of 12869 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 106 s`; asan `ran 3974 of 12894 tests (phases: all; flavors: asan; ...) in 194 s`; tsan `ran 3598 of 12919 tests (phases: all; flavors: tsan; ...) in 265 s`; all passed.

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 7 nits. Fixed: `language = asm` was refused by the build-file check (test added); `asan_options`/`plain_options`/`tsan_options` skipped the production-zone refusal of `options` (fixed, no test: a scan-fixture case is Day 523's); `OwnCxxStandard` ignored the `gcc:`/`notgcc:` prefixes (now reads the options as the compile does; test added); `.S` went to cl as C++ (`/TC`; test added); a private link's probe include directories and exported feature defines reached its dependents (now only the visible set; the comparison with CMake is unchanged). Declined: `link_options` on a library is silently ignored (documented key for programs and tests; no case today); a root or build path with a blank breaks the quoted `ENGINE_SOURCE_DIR` define (the same limit the CMake build has for blanks in paths; the check scripts refuse such roots). The regression tests were not each shown to fail without their fix. STATUS.md: updated.
