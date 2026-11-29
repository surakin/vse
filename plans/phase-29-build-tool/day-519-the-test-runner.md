# Phase 29 / Day 519 — The Test Runner

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 518.

`vsebuild test` runs what ctest runs: every Catch2 case in its own process, every other test, with their properties.

## Tasks

- [ ] `tools/vsebuild/test/`: test discovery after a test executable links (run it with Catch2's `--list-tests` and the reporter that gives names and tags in a parseable form, as `catch_discover_tests` does; cached by the executable's hash), the test name with the flavor suffix (` [asan]`, ` [tsan]`) as ctest shows it today, so test names in `KNOWN-ISSUES.md` and the day files stay valid.
- [ ] Each test case in its own process (`os::Process`), in parallel (`--jobs`), with its properties from markers and `test:` lines: timeout (killed and reported), environment, `will_fail`, `skip_return_code` (reported as skipped), `serial` and `lock=<name>` (never two with the same lock at once), the working directory ctest uses today; the death-test child protocol unchanged.
- [ ] Non-Catch2 tests (the gates, the scripts, the probes) declared by their `test:` lines: the program and its arguments, written in `tests/phases.txt` with the same syntax extended by a `run:` field, or by a `[test.<name>]` section of the directory's `build.conf` where the arguments need build paths (decide which on the day and write it in the guide).
- [ ] Labels: the phase label from `tests/phases.txt` (the same rules as `EnginePhaseMap.cmake`), the flavor, and `soak`, `display`, `crash`, `docs` from markers; `vsebuild test -L <label>` and `--exclude-label`.
- [ ] Results: a summary with passed, failed, skipped and timed-out counts, the failed names, the slowest ten; the output of failed tests printed whole; everything kept in `build/vse-<configuration>/Testing/test-output.log` (the path `test-phase.sh` uses today, under the new tree).
- [ ] On Windows the runner starts a test so that a Debug CRT assertion does not open a dialog (find what ctest does that a direct run does not, and do the same; `feedback_windows_tests_through_ctest`): written today, checked on Day 532.
- [ ] Equality with ctest for what is built so far: `vsebuild test --list` against `ctest -N -L` for the foundation, vendored and debug tests, per flavor: the same names; then run them under both and compare results.
- [ ] `EnginePhaseMap.cmake`'s parser rules ported (patterns, `test:` globs, `flavors` lines); `test_phase_labels`' checks run against the runner's list too.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 537.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild test` lists the same tests as ctest for everything built so far, runs them with their properties, and gives the same results.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
