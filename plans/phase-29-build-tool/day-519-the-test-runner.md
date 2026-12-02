# Phase 29 / Day 519 — The Test Runner: Catch2 Cases

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 518.

`vsebuild test` runs what ctest runs for the Catch2 executables: every case in its own process, with the same names, labels and selection. The other tests and the rarer properties are Day 520 (the day was split on Day 506, when the inventory showed the test layer at about twice the size the plan assumed).

## Tasks

- [x] `tools/vsebuild/test/`: discovery after a test executable links: run it with `--list-tests --reporter xml` (names, tags, and the source file and line of each case, which markers are matched by), the way `catch_discover_tests` does; cached by the executable's hash **and** the phase map's and the markers' content, so an edit of `tests/phases.txt` relabels without a relink (today phases.txt is a `LINK_DEPENDS` of every test target for this reason; inventory tests A11).
- [x] Test names as ctest shows them today, so the names in `KNOWN-ISSUES.md` and the day files stay valid: the case name plus the executable's suffix: the flavor ones (` [asan]`, ` [tsan]`) and the variant ones (` [portable]`, ` [checks off]`, ` [no dSYM]`, ` [alloc count]`, ...; inventory tests F12); hidden cases (`[.]`) are not tests.
- [x] Per-executable and per-flavor tag exclusion (`~[gpu]`, `~[x11]` and the others of today), as a `test_exclude_tags` key of the build file or its `[flavor.<name>]` section (inventory tests B43).
- [x] Each case in its own process (`os::Process`), in parallel (`--jobs`), with the marker properties of the spec's table: timeout (killed and reported), environment, `lock=<name>` (the `display` and `build_tree` locks of today: never two holders at once); the working directory and environment ctest gives a test today (the build directory of the test, `ENGINE_TEST_TMP_DIR` and the test-tmp directories that are made at configure today, made by the runner instead; inventory engine #24); the death-test child protocol unchanged.
- [x] Labels: the phase label from `tests/phases.txt` (the rules of `EnginePhaseMap.cmake`, ported: patterns, `test:` globs, the `flavors` lines), the flavor, the per-directory labels of today (`spatial`, `network`, `debug`, `engine_library`, ...), and the marker labels; `vsebuild test -L <regex>` and `-LE <regex>` with ctest's meaning.
- [x] Results: passed, failed, skipped and timed-out counts, the failed names, the slowest ten; a failed test's output printed whole; everything kept in `build/vse-<configuration>/Testing/test-output.log`.
- [x] On Windows the runner starts a test so that a Debug CRT assertion does not open a dialog (find what ctest does that a direct run does not, and do the same; `feedback_windows_tests_through_ctest`): written today, checked on Day 533.
- [x] Equality with ctest for the Catch2 executables built so far (foundation, vendored, debug): `vsebuild test --list` against `ctest -N` with labels, per flavor: the same names and labels; then run under both: the same results.
- [x] Today's CMake test properties of the executables built so far move onto marker lines in the test sources (`// vsebuild: ...`), or onto `[flavor]` keys for tag exclusions (moved here from Day 509; Day 520 does the non-Catch2 tests).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild test` lists, labels and runs every Catch2 case built so far with the same names, labels and results as ctest.

## Notes

- Written 2026-11-29 with the phase plan; split on Day 506 (Day 520 holds the other tests).

## Post-implementation code review

`/code-review high` over the day's diff: 8 findings, 5 fixed, 1 declined, 2 covered by the fixes (no separate change).

- **Fixed (important): `vsebuild test --dry-run` / `--plan-digest` fell through** to listing and running tests after printing the build's plan. `test` now refuses both options (exit 64); `bootstrap_smoke.sh` checks it.
- **Fixed (important): a typo'd target or an unbuilt executable exited 0** with "0 passed ... of 0". `BuildCatalog` now errors for a named target that is not a test target, and `Test()` exits 2 when a named executable is not built. Test: "a named target that is not a test target is an error" (it returned true before the fix).
- **Fixed: no default timeout.** A test without `timeout=` now gets ctest's 1500 s (also what keeps a Windows dialog from hanging a run, with the second finding below).
- **Fixed: a failed wait could read as a pass.** `ProgramResult::failed` now makes `Judge` report Failed with the reason (no unit test: the failure cannot be produced without faking the system call; found by reading).
- **Fixed: character references beyond U+FFFF** were encoded as three bytes; the four-byte form is added. Test: "a character beyond the basic plane in a name is read whole" (fails before).
- **Fixed: `--jobs` default of 0** when the processor count is unknown is now 1.
- **Declined: `--verbose` also reaches the build's output.** Deliberate: one flag for a command that builds then runs; the build's commands are only echoed with it.
- **Windows start (`SetErrorMode` only, unverified):** recorded in `KNOWN-ISSUES.md`; the default timeout above bounds a hang; the Debug CRT dialog question is Day 533.
- **`STATUS.md`, day file, `KNOWN-ISSUES.md`:** updated in the commit.

Found by me, not the review: two bugs of mine while testing: the runner's output files were named by test position only, so concurrent runs in one tree overwrote each other (a failing test under `ctest -j`, reproduced with six copies, fixed with a per-run id); and the new sources clashed with names in the single-unit bootstrap (`Trim`, `DirectoryOf`, `Outcome`, renamed).

Runs: plain `ran 809 of 12974 tests (phases: 0 1 3 6 7 10 12 29; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 39 s`; asan `ran 366 of 12974 tests (phases: 0 1 3 6 7 10 12 29; flavors: asan; ...) in 11 s`; tsan `ran 189 of 12974 tests (phases: 0 1 3 6 7 10 12 29; flavors: tsan; ...) in 3 s`; all passed. `ctest -L docs`: 13 of 13. Clean builds of `vsebuild` and `vsebuild_tests`: Clang and GCC, unity on and off. `test_runner_check`: 1536 tests of 12 executables in every flavor, the same names and labels as ctest, none left over on either side. Under `vsebuild test` on the scratch tree 940 passed, 20 skipped and 6 failed (the demo-program cases, `KNOWN-ISSUES.md`).
