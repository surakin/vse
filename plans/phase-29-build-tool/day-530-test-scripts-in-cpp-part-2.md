# Phase 29 / Day 530 — The Test-Side CMake Scripts in C++ (Part 2)

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 529.

The rest, including the tests of the test layer itself and of the Windows toolchain files.

## Tasks

- [ ] Ported: `tests/phase_labels/check.cmake` (`test_phase_labels`: the flavors per phase, read from `vsebuild test --list`), `tests/test_phase_script/check.cmake` (the selection tests, now against `vsebuild test`), the remaining `tests/**/*.cmake` the inventory lists.
- [ ] `tests/windows/discovery/` tested the CMake toolchain files' discovery of MSVC, the SDK and clang-cl: its cases become tests of `vsebuild`'s discovery (Day 511's fixtures plus the real machine on Day 533); the scratch CMake project in it is deleted on Day 537.
- [ ] After this day the only `.cmake` files of ours are the build itself (`cmake/*.cmake`, the toolchain files) and the `CMakeLists.txt` files (checked by a `find`, recorded).
- [ ] The scripts under `game/`: `game/rhi_demo/expect_run.cmake` (the runner behind about 60 demo and GPU tests: exit code, output patterns, timeouts), `game/common/readme_current.cmake`, `game/common/settings_cli_check.cmake`, `game/renderer_demo/check_assets.cmake`; and the ones named only as "the rest" until now: the five cross-syntax scripts, the four backend-list scripts, `check_lifecycle_list`, the macOS run wrappers (`run_cocoa_host.cmake`), `ios_header_check` and `tutorial_doc_check` (both done on Day 529), the `test_phase_script` helpers; the six `CTestTestfile.cmake` fixtures of `test_phase_labels` become fixtures in the runner's list format (inventory tools G).
- [x] (done on Day 529) `engine_shared_option` read `CMakeCache.txt`: it reads the configure's choices file instead (inventory tests 528 row).
- [ ] The closing `find` covers `tools/`, `tests/`, `game/` and `shaders/`.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Every CMake-script test or check of ours is C++ with the same result; the only CMake left is the build itself.

## Progress (2026-12-04, in part; the day is not done)

Done, each with its script deleted after the same report on the tree and on the fixtures (ctest on Linux; `test_runner_check` for the sections vsebuild lists):

- `backend_lists_check` gained `--kind io|net|settings|window|lifecycle` (the four backend-list scripts and `check_lifecycle_list.cmake`); sections `[test.*]` in `tests/{io,net,settings,foundation,rhi}/build.conf`.
- `cross_syntax_check` (`--kind debug|io|rhi|settings|types --triple T`): the five `check_*cross_syntax.cmake`; sections per platform.
- `expect_run` (`--code --out [--skip-if] [--skip-no-display] [--forbid] -- program args`): `game/rhi_demo/expect_run.cmake`; 22 registrations rewritten (the `-E env` ones keep `cmake -E env`). The 164 demo, probe and viewer tests passed or skipped (no display session) under ctest.
- `demo_checks` (`readme_current`, `assets_current`, `settings_cli golden|regex|reproduce`): the three scripts under `game/`; 34 tests. The settings check runs the demo with an environment of its own (`replace_environment`) and keeps stdout and stderr apart.
- `macos_checks` (`autorelease_pools`, `validation_planted`, `cocoa_host`): the three macOS runner scripts; tested here with stand-in programs only (a Mac run is the user's).

Left (not started): `tests/phase_labels/check.cmake` (reads `ctest -N -V`; its fixtures are ctest trees), `tests/test_phase_script/*.cmake` (five scripts that run `scripts/test-phase.sh --dry-run` and compare with `ctest -N`), `tests/windows/discovery/check.cmake`, the closing `find`, the Day 529 leftovers of the list, the day's runs, review and STATUS.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
