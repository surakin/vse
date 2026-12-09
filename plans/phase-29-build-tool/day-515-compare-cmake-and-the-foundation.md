# Phase 29 / Day 515 — `vsebuild compare-cmake` and the Foundation Layers

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 514.

The first layer built by both systems from the same tree, compared command by command.

## Tasks

- [x] `vsebuild compare-cmake <cmake build dir>` (Day 506's rules): normalizes both `compile_commands.json` files and the CMake link lines (`ninja -C <dir> -t commands` during coexistence), and lists: files only one side compiles, files whose flags differ (the differing flags shown), executables whose set of object files (by source path) or system libraries differs; exit non-zero when a difference is not listed.
- [x] `tools/vsebuild/cmake_differences.txt`: one line per intended difference, `<kind>|<path or target>|<reason>` (expected first entries: the foundation's four CMake libraries are map modules; the tool's own unity batching); a stale entry fails, like the gates' allow lists; the file is deleted on Day 538.
- [x] Build `base`, `os`, `mem`, `log`, `containers`, `string`, `math`, `bytes`, `io`, `sync`, `cstr`, `lang`, `settings` (not yet `debug`: it needs libbacktrace and sentry, Day 517) with `vsebuild` in plain, asan and tsan, unity on and off, Clang and GCC; run the comparison with unity off for both compilers; fix the tool until the only differences are listed ones.
- [x] `compare_cmake_check` (ctest, phase 29, labelled to run only where both trees exist): runs the comparison for the layers moved so far; each later layer day extends its list of targets.
- [x] The tool's guide page gets the comparison's command and its file format.
- [x] Find why CMake's first no-change build after a clean build takes 19.5 s (Day 506's baseline: later ones take 50 ms) and record it in the spec's Appendix B, so the speed comparison measures like with like.
- [x] The `build.conf` files of the foundation's test directories that need more than the scan gives (extra include directories, sources from outside the directory, several executables in one directory as `[variant]` sections: `tests/foundation`, `tests/io`, `tests/types` with its portable variant, ...; inventory tests B2, B4, D1, D2), so their executables build under `vsebuild` (moved here from Day 509). *Amended during the day:* a test source includes Catch2's headers, whose build file (and generated configuration header) is Day 516's, so today the build files make the scan's test targets equal CMake's (names, sources, flavors, defines, include directories) and the comparison covers their compile commands; they compile, link and pass on Day 516. `foundation_tests` links the platform layer and joins the comparison on Day 523.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** The foundation layers below `debug` build under `vsebuild` in every flavor and both unity modes with both compilers, and the comparison with CMake is clean apart from listed differences.

## Notes

- **Differences Day 509 found between the scan and the CMake targets** (libraries and programs under engine/, game/, tools/), for `cmake_differences.txt`: the foundation's `foundation_base`, `_io`, `_debug`, `_settings` are the map modules `base`, `os`, `mem`, `log`, `math`, `string`, `io`, `os_services`, `debug`, `settings`; `rhi/null` and `game/common` are libraries of their own (CMake compiles them into `rhi` and into their users); a program module's other files form `<dir>_lib` for every program (CMake has one only for some: the scan adds `asset_mint_lib`, `container_bench_lib`, `crash_extract_lib`, `ecs_bench_lib`, `script_demo_lib`); names: `renderer_demo_mint` is `renderer_demo_mint_assets` (after its file), `render_features_lib` is `render_features_demo_lib` (after its directory), `vsebuild_graph` is `tools_vsebuild_graph` (after its module); `engine_c_noimport` is a variant (Day 522). The test programs were not compared on Day 509.
- **What the day built (2026-12-01, Linux).** `tools/vsebuild/compare/` reads `ninja -t commands` (shell-split, response
  files and CMake's `Unity/unity_*` files expanded) and the plan's commands, puts both in one form (paths as `${source}` and
  `${build}`, compiler by name, defines and warnings as sets, include directories and options in order, links as the
  sources that reach them through objects and archives, system libraries in order and once each) and reports nine kinds
  of difference; `cmake_differences.txt` lists the intended ones with `*`/`?` patterns, and an entry is stale only when the
  head of its pattern names something compared. The modules the task lists by their old names (`containers`, `bytes`,
  `sync`, `cstr`, `lang`) are headers or part of the map module `base`; the libraries built are `base`, `os`, `mem`, `log`,
  `math`, `string`, `io`, `os_services`, `settings` in plain, asan and tsan, unity on and off, Clang and GCC
  (`build/vse-f-{clang,gcc}-{on,off}`), and the tool with them in the unity-off trees; in a unity tree the tool's link
  fails as on Day 514 (the `debug` library's one object needs libbacktrace and sentry-native, Day 517).
- **What the comparison found and the tool now does like CMake:** the sanitizer link flags come after `-Wl,--build-id`;
  `dl` is a probe on every platform (`-ldl` on Linux only) and `engine/foundation/os/build.conf` names it, so `os` users
  link it as CMake's `foundation_base` users do (CMake's two extra `-ldl` on `lang_tests` and `sync_tests` are listed).
  `tests/support` makes no library (`kind = none`): its sources register listeners by static initializer and a static
  library would drop them. `tests/cstr/os_console_test.cpp` was renamed `os_console_posix_test.cpp`, the scan's rule for a
  POSIX-only test, which CMake built on Linux and macOS only by hand.
- **Listed differences, each with its reason in the file:** the foundation's four CMake libraries against the map modules
  (objects reach the links through other libraries); the include-directory order (the module map's); `tests/support` on
  every test's include path; `-I engine` for the tool's `main.cpp`; the crash layer's vendored libraries and their `-lrt`
  and `-lpthread` (until Day 517); Catch2 (until Day 516). 4411 listed differences, 0 unlisted, 0 stale against
  `check-nounity` and `check-gcc-nounity` (unity off) and `linux` and `check-gcc` (unity on); `check-shared` is skipped.
- **The first no-change build after a clean one** (19.5 s on Day 506): with `slangc` installed the next build reaches the
  shader mint commands through the compiles' depfiles, finds the committed `shaders/*.inc` older than `shader_mint` and
  reruns every mint and every compile that includes a shader (33.0 s, 205 commands, in a fresh tree); the build after is
  0.04 s. Recorded in the spec's Appendix B; Day 536 measures the third build after a clean one.
- **Runs.** `vsebuild_tests "[compare],[probe],[rules]"` 511 assertions in 49 cases; `compare_cmake_check` 1.9 s; `scripts/test-phase.sh --affected` (plain, after the review):
  `ran 3535 of 12862 tests (phases: 0 1 2 3 4 5 6 7 9 10 11 12 14 15 16 17 18 19 20 22 29; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 67 s`, passed (before the review: `ran 3529 of 12856`, passed) (it widened through
  `tests/phases.txt`, `tests/cstr` and the probes). Its long-test warning named three tests already tracked by
  `plans/maintenance/test-time.md` (`HashGrid: 100,000 random operations ...` 54.3 s, `Device allocation failures at any
  point ...` 45.7 s, `The pipeline cache is written at shutdown ...` 44.7 s, run beside the rest). No sanitizer runs: the
  day changed no concurrency, lifetime or memory code. `ctest -L docs` 13 of 13. Clean under CMake in `linux`,
  `check-gcc` and `check-nounity`.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 9 findings (3 important, 6 nits), all fixed. Each fix has a regression test in
`tests/vsebuild/compare_test.cpp` (6 new cases), and each test was shown to fail with its fix taken out, except the
script's (finding 3), which was checked by hand.

1. **Important: Windows command lines were split with POSIX quoting** (`C:\src\a.cpp` lost its backslashes), CMake's
   `cmd.exe /C "..."` links and `cmake -E vs_link_exe ... -- link.exe` were skipped, and `/out:` was matched only in
   capitals. Fixed: a `QuoteStyle` (the Windows command line's rules for an MSVC or clang-cl tree, chosen from the
   tree's toolchain, also for response files), `cmd /C` unwrapped, the link after `--` read, `/OUT:` matched in any
   case. Still not run against a real Windows tree (`KNOWN-ISSUES.md`).
2. **Important: a comparison of some of the targets reported entries with a `*` head as stale.** Fixed with
   `--partial` (no entry is judged stale); the full comparison in `compare_cmake_check` still judges every entry.
3. **Important: `compare_cmake_check` guessed GCC from the compiler's file name** (`/usr/bin/c++` passed as Clang).
   Fixed: it reads `CMAKE_CXX_COMPILER_ID` from the `CMakeFiles/<version>` directory of the CMake that configured the
   tree, and skips (77) a compiler it does not compare. Checked on `linux` (Clang) and `check-gcc` (GNU); no automated
   regression test (it would need a CMake tree configured with `c++`).
4. Nit: our side's missing response file was ignored, leaving the command incomplete. `PlanCommands` now returns false
   with the node and the file named.
5. Nit: a `-E`/`-S`/`/E`/`/P` step was read as a link, and a compile of a non-source (a precompiled header) took the
   build directory as its source. Both are skipped now.
6. Nit: links were keyed by file name only (one overwrote another of the same name). They are now grouped by name and
   flavor and paired in order.
7. Nit: only the first matching entry was marked used, so a narrow entry under a broad one went stale. Every matching
   entry is marked now.
8. Nit: `ninja` was run from `PATH`. Now it is the tree's `CMAKE_MAKE_PROGRAM` (`MakeProgramFromCache`), `ninja` when
   the cache names none.
9. Nit: this file said "eleven kinds"; it is nine.
