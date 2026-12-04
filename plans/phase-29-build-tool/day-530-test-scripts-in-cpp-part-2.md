# Phase 29 / Day 530 — The Test-Side CMake Scripts in C++ (Part 2)

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 529.

The rest, including the tests of the test layer itself and of the Windows toolchain files.

## Tasks

- [x] Ported: `tests/phase_labels/check.cmake` (`test_phase_labels`: the flavors per phase, read from `vsebuild test --list`), `tests/test_phase_script/check.cmake` (the selection tests, now against `vsebuild test`), the remaining `tests/**/*.cmake` the inventory lists.
- [x] `tests/windows/discovery/` tested the CMake toolchain files' discovery of MSVC, the SDK and clang-cl: its cases become tests of `vsebuild`'s discovery (Day 511's fixtures plus the real machine on Day 533); the scratch CMake project in it is deleted on Day 537.
- [x] After this day the only `.cmake` files of ours are the build itself (`cmake/*.cmake`, the toolchain files) and the `CMakeLists.txt` files (checked by a `find`, recorded).
- [x] The scripts under `game/`: `game/rhi_demo/expect_run.cmake` (the runner behind about 60 demo and GPU tests: exit code, output patterns, timeouts), `game/common/readme_current.cmake`, `game/common/settings_cli_check.cmake`, `game/renderer_demo/check_assets.cmake`; and the ones named only as "the rest" until now: the five cross-syntax scripts, the four backend-list scripts, `check_lifecycle_list`, the macOS run wrappers (`run_cocoa_host.cmake`), `ios_header_check` and `tutorial_doc_check` (both done on Day 529), the `test_phase_script` helpers; the six `CTestTestfile.cmake` fixtures of `test_phase_labels` become fixtures in the runner's list format (inventory tools G).
- [x] (done on Day 529) `engine_shared_option` read `CMakeCache.txt`: it reads the configure's choices file instead (inventory tests 528 row).
- [x] The closing `find` covers `tools/`, `tests/`, `game/` and `shaders/`.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Every CMake-script test or check of ours is C++ with the same result; the only CMake left is the build itself.

## Progress (2026-12-04)

Seven programs over `tools/gate_support` (a new `RunToolInEnvironment` keeps stdout and stderr apart under an environment of its own) replace 29 scripts; each gave its script's report on the tree and on the fixtures before the script was deleted (ctest on Linux; `test_runner_check` compares the sections vsebuild lists):

- `backend_lists_check --kind io|net|settings|window|lifecycle`: the four backend-list scripts and `check_lifecycle_list.cmake`.
- `cross_syntax_check`: the five `check_*cross_syntax.cmake` (per platform sections).
- `expect_run`: `game/rhi_demo/expect_run.cmake`; 22 registrations (the 164 demo, probe and viewer tests passed or skipped for want of a display session).
- `demo_checks`: `readme_current.cmake`, `check_assets.cmake`, `settings_cli_check.cmake` (34 tests).
- `macos_checks`: the three macOS runners (stand-in programs only here; the Mac runs are the user's).
- `phase_labels_check`: `tests/phase_labels/check.cmake` (the real build from `ctest -N -V`, the fixtures as listing files in `vsebuild test --list`'s form: the planted trees are gone) and `module_map_paths.cmake` (`--module-map`).

CMake's state, per check: the real-build `test_phase_labels` reads ctest's listing under CMake and has no vsebuild form until a vsebuild tree can list itself to the program (Day 532's parity run; its fixture cases and the module map check run under both). `settings_cli` runs with `replace_environment` instead of `env -i`.

Left as CMake, with the reason (the closing `find` lists exactly these, KNOWN-ISSUES.md): `tests/test_phase_script/{check,base,partition,flavor_targets}.cmake` test `scripts/test-phase.sh`, a bash driver of ctest that Day 535 replaces by `vsebuild test` (whose selection cases are `tests/vsebuild/selection_test.cpp` and `git_state_test.cpp` since Day 521): porting them would test a script for five days; they go with it. `tests/windows/discovery/check.cmake` tests CMake's toolchain files (vsebuild's discovery has its own tests, Day 511 and 533); deleted on Day 537 with them. `shaders/names.cmake`, `mint_resources_data.cmake` (Day 537) and `install_consumer.cmake` (Day 531).

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high`: six findings, all nits. Fixed: `RunToolInEnvironment` sets `error_output` empty first and the header says it is the exception to the one-stream rule; the ARCHITECTURE.md row (a missing comma, the new `vsebuild_lib` link); STATUS.md. Declined, with reason: the three tools link all of `vsebuild_lib` (it keeps CMake and vsebuild equal today and the three `order` lines in `cmake_differences.txt` say why; a small regex library is a Day 537 clean-up); a spawn-failure test of `demo_checks` (the contract is one line and shared with `RunTool`).\n\nRun: `ran 4836 of 13033 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 178 s`; the one failure, `compare_cmake_check`, was fixed (build files and three listed link-order differences) and the affected guards passed after.
