# Phase 29 / Day 539 — Deleting CMake

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Days 536, 537 and 538 and the user's decision to delete (asked at the end of Day 538).

Every CMake file leaves the repository, and nothing still needs one.

## Tasks

- [x] Deleted: every `CMakeLists.txt` (ours and `third_party/`'s), `cmake/` (the `.cmake` files, `EngineConfig.cmake.in`, the toolchain files; `engine.manifest` is not CMake's and moves to `engine/foundation/os/windows/` beside the code it describes, embedded by the tool), `CMakePresets.json`, `tests/windows/discovery/`'s scratch project, `tools/vsebuild/cmake_differences.txt` and `vsebuild compare-cmake` with its test.
- [x] The module map's `target` lines removed and its `syslib` lines rewritten as probe names (the mapping table of Day 512 removed); `module_deps_check` no longer scans `CMakeLists.txt`.
- [x] Every remaining mention of CMake, ctest, Ninja or a preset in the repository found by a search and fixed (scripts, `.gitignore`, `.clang-format-ignore`, `.git-blame-ignore-revs` comments, `docs/`, `README.md`, the vendored libraries' `VENDORED.md`), except in dated history (`PLAN.md`'s log, finished day files, dated `STATUS.md` entries) and in the writer of `EngineConfig.cmake`.
- [x] `BUILD.md`: CMake and Ninja removed from the prerequisites on every platform; `CLAUDE.md`: the coexistence wording removed.
- [x] A gate (`no_cmake_check`, phase 29): fails on any `CMakeLists.txt`, `*.cmake` or `CMakePresets.json` in the tree (the writer of `EngineConfig.cmake` writes it at install time, not into the tree).
- [x] (GitHub CI instead of a container; the PC and Mac plain runs stay in `KNOWN-ISSUES.md`) A fresh clone on Linux with CMake uninstalled (a container): bootstrap, build, `vsebuild test --all --flavor all`; the final line recorded. The PC and the Mac rerun their plain suites without CMake on the path; their lines recorded (or the runs listed in `KNOWN-ISSUES.md` for the phase's close).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 540.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** No CMake file is left in the repository, the gate keeps it so, and a clean machine without CMake builds and tests everything.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high`, 2026-12-10: 7 findings.

1. `engine_install_consumer` failed on a shared tree with CMake installed (its consumer project was deleted). **Fixed:** `install_consumer` writes the project into its scratch directory; run on a `--shared` tree.
2. `module_deps_check` skipped links to modules with a `/` in their name, and to programs and `_lib` targets. **Fixed:** `ModuleMap::ModuleOfTarget`, test `module_deps_check_link_target`.
3. `tests/module_map.txt` listed two deleted files and nothing ran the check of it. **Fixed:** lines removed, test `test_phase_labels_module_map`.
4. The header checks, toolchain discovery tests and the macOS production-options check were dropped unported. **Declined for now:** they need the PC and the Mac; listed in `KNOWN-ISSUES.md`.
5, 6. Guides, `BACKEND.md` files and comments described deleted files. **Fixed** by the sweep.
7. `ARCHITECTURE.md` not updated. **Fixed.**

## Runs (2026-12-10, Linux)

- Fresh clone, `cmake`, `ctest` and `ninja` hidden from `PATH` (none was called): `vsebuild build --flavor all` 0 failed; `vsebuild test --all --flavor all`: `ran 13061 of 13061 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 543 s`, 12754 passed, 0 failed, 307 skipped.
- Not run: a machine with CMake uninstalled (an Ubuntu container got as far as finding that the sanitizer flavors need compiler-rt, now in `BUILD.md`); the PC; the Mac. See `KNOWN-ISSUES.md`.

## The macOS header and production-option tests (the Mac, 2026-12-10)

`macos_header_apple_first`, `_apple_last`, `_planted` and `macos_production_options_planted` are `[test.*]` sections of `tests/macos/build.conf`, run by new modes of `macos_checks`, with the compile line of `macos_production_probe` (a production `.mm` program). arm64 and x86-64: `vsebuild test --all -R macos_(header|prod)` 4 passed, 0 failed each; the planted `try` compiles when `-fexceptions` is added (the check then fails: shown). `/code-review high`: 7 findings. Fixed: the listing failure is no longer read as an empty list; one compile helper for both checks; the checks refuse an empty flag list; the planted-clash match needs `file:<digit>`; an unknown `--mode` names the valid modes; stale CMake mentions in `tests/macos/build.conf`. Declined: the 120-column comment lines of `.inc`/`.mm`/`build.conf` (the style the files had; clang-format leaves comments of the `.inc` alone); the day-file record is this section.

## The sweep and the Windows tests (2026-12-11, Linux)

Comments, guides, build files and `BACKEND.md` files no longer describe CMake, `ctest` or Ninja as part of this repository; `ctest_name` and `ctest_soak_name` are `test_name` and `test_soak_name`. What still says CMake is about `EngineConfig.cmake` (written by `vsebuild install` for hosts) and the gate. `windows_header_check`, `_planted` and the two discovery tests are `tools/windows_checks` with sections in `tests/windows/build.conf`. Full run before the review: `ran 13061 of 13061 tests (phases: all; flavors: all; ...)`, 4 failed: three `docs_links` forms (an orphaned page, fixed) and the core-dump test (flaky, `KNOWN-ISSUES.md`).

**Second review (2026-12-11, the sweep and the Windows tests):** 9 findings, all fixed: the PowerShell crash scripts and four pages still named the old build trees; a guide named a `death_tests` key that does not exist; the ABI check's message named a deleted target; two references to build files that do not exist; garbled prose from the scripted rewrite; `ARCHITECTURE.md` and `KNOWN-ISSUES.md` lines; the planted Windows header check now needs the error on one line. No regression test is possible for the Windows ones on Linux. Full run after the fixes: `ran 13061 of 13061 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 502 s`, 12754 passed, 0 failed, 307 skipped.

GitHub CI run 48673280318: Linux `ran 4913 of 5044` and macOS arm64 `ran 4755 of 4816`, 0 failed; Windows `ran 4641 of 4736`, 3 failed: `no_cmake_check` (it walked the `VULKAN_SDK/` the workflow unpacks into the checkout; fixed, with a fixture), `engine_c_acceptance_scene` and a reactor signal test (both in `KNOWN-ISSUES.md`). The four ported Windows tests passed.

CI run 48677308969 (commit `df0f6cd7`): Linux `ran 4913 of 5044` and macOS arm64 `ran 4755 of 4816`, 0 failed; Windows `ran 4641 of 4736`, 1 failed: `engine_c_audio_live` (flaky, `KNOWN-ISSUES.md`); `no_cmake_check` and the four ported tests passed.
The rerun of that Windows job: `engine_c_audio_live` passed and one other test failed (`Independent passes record on several threads`, flaky, `KNOWN-ISSUES.md`).

**Clean-machine check on GitHub CI (2026-12-15, run 49615422349, commit `54ebe40c`):** each job removes CMake and Ninja from the runner and fails if one is still on `PATH`, then bootstraps, configures, builds and tests (plain). Linux `ran 4913 of 5044`, 4796 passed, 0 failed; Windows (MSVC) `ran 4641 of 4736`, 4400 passed, 0 failed; macOS arm64 `ran 4755 of 4816`, 4479 passed, 0 failed (its job needed two reruns: GitHub gave it no runner). Asan and tsan are not run on CI; the all-flavor run is the local one (CMake hidden from `PATH`).
