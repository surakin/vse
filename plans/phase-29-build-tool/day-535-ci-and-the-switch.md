# Phase 29 / Day 535 — CI on `vsebuild` and the Switch

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Days 532-534.

`vsebuild` becomes the build the project names; CMake stays in the tree, unused by the rules, until the user decides.

## Tasks

- [x] `.github/workflows/ci.yml`: every job bootstraps (`./bootstrap.sh`, or `bootstrap.ps1` on Windows), configures the job's configuration and runs `vsebuild test --all --no-display`; CMake and Ninja are no longer installed by the workflow; one run green on all three runners (or failing only on the known CI issues of `KNOWN-ISSUES.md`), its run number recorded.
- [x] `CLAUDE.md`: every command that names CMake, a preset, a build tree `build/<preset>` or ctest is rewritten for `vsebuild` (the test rules, the docs rule's `cmake --build ... --target docs`, the unity rule's `SKIP_UNITY_BUILD_INCLUSION` (now a build-file key), the warnings rule's `cmake/EngineCompilerOptions.cmake` (now the tool's option table), the platform sections' build and test commands); a section "The build is `vsebuild`" says where build files are allowed and what they must say.
- [x] `BUILD.md`: CMake and Ninja move to "needed only until CMake is deleted"; the bootstrap is the first step on each platform.
- [x] `docs/guide/building-and-testing.md` and `docs/guide/linux.md`, `windows.md`, `macos.md`: the build and test commands are `vsebuild`'s; `scripts/test-phase.sh` becomes a wrapper over `vsebuild test` (kept for muscle memory, or removed: the day decides and records it).
- [x] `STATUS.md`'s build and test commands are `vsebuild`'s.
- [x] From this commit on, a day is built and tested with `vsebuild`; CMake is not maintained further (a change that breaks it is acceptable and noted), so the next days need not keep both green.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 540.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** CI, `CLAUDE.md`, `BUILD.md`, the guides and `STATUS.md` all use `vsebuild`; CI is green on all three runners without CMake.

## Results (2026-12-08, Linux)

- **CI:** `.github/workflows/ci.yml` bootstraps (`./bootstrap.sh`, `./bootstrap.ps1`), configures (`linux`, `windows-msvc`, `macos-clang-arm64`) and runs `vsebuild test --all --no-display` on each runner; CMake and Ninja are not installed; the paths filter names `**/build.conf` and the bootstrap scripts instead of CMake files; the log artifacts are `build/vse-<configuration>/Testing/`. First run: 48184805708 (commit b15234e3; the earlier pushes had gone to the GitLab remote, not GitHub): Linux and macOS green, Windows 5 failures (four `debug_no_network_*` of the demos and benches ran the ELF form on Windows, fixed with `platforms = linux`; `engine_c_audio_live` failed on the hosted runner; both in `KNOWN-ISSUES.md`). Run 48188317045 (commit `4bb56101`) was green on all three runners.
- **`scripts/test-phase.sh` decision:** it is a wrapper over `vsebuild test` (same options, same last line, `--start-day` and `--affected` unchanged); the script that drove CMake and ctest is `scripts/test-phase-cmake.sh`, which only the `test_phase_script_*` tests of CMake use and which goes with CMake.
- **Documents:** `CLAUDE.md` (new section "The build is `vsebuild`"; the test, unity, warnings, platform and documentation rules name the tool), `BUILD.md` (bootstrap first; CMake and Ninja "until CMake is deleted"), `docs/guide/{building-and-testing,linux,windows,macos,getting-started}.md`, `README.md`, `STATUS.md`.
- Open items (shared-library tests, script-running tests): `KNOWN-ISSUES.md`, "The switch to `vsebuild`".
- End-of-day run: `ran 402 of 5004 tests (phases: 3 6 29; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 6 s` (`scripts/test-phase.sh --affected` through the wrapper, 401 passed, 1 skipped); `scripts/test-phase.sh --all -L docs` passed (12 tests, the agent's run).
- No C++ code changed on this day, so no build matrix was repeated.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 6 findings.

- **Fixed:** (1) `CLAUDE.md` named `test_phase_labels` as the check for a source directory without a map line; it does not run under vsebuild: the rule now says `--affected` stops on it and `phase_labels_check` is the program. (2) the guide called the `test_phase_*` tests live: a note now says which checks only CMake runs. (3) the documentation rule's sample check: `docs_samples` is named as CMake's until vsebuild runs it. (4) guide pages the day had not touched still named `cmake --build ... --target shaders`, `ctest`, `-DENGINE_BUILD_SHARED=ON`, `cmake --install`: rewritten (`vsebuild build shaders`, `vsebuild test`, `--shared`, `vsebuild install`; the word ctest for a test is "test"). (5) the CI workflow comment says which checks CI no longer covers. (6) the wrapper warns when the tool is older than the sources.
- **Declined:** the fixture `tests/test_phase_script/fixtures/diff_runner.txt` still names `scripts/test-phase.sh`: those cases test the old script's runner rule and go with CMake; the new wrapper has no logic to test beyond finding the tool (the selection is `tests/vsebuild/selection_test.cpp`'s). The CI run before relying on it: see below.
