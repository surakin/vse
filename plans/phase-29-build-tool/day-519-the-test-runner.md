# Phase 29 / Day 519 — The Test Runner: Catch2 Cases

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 518.

`vsebuild test` runs what ctest runs for the Catch2 executables: every case in its own process, with the same names, labels and selection. The other tests and the rarer properties are Day 520 (the day was split on Day 506, when the inventory showed the test layer at about twice the size the plan assumed).

## Tasks

- [ ] `tools/vsebuild/test/`: discovery after a test executable links: run it with `--list-tests --reporter xml` (names, tags, and the source file and line of each case, which markers are matched by), the way `catch_discover_tests` does; cached by the executable's hash **and** the phase map's and the markers' content, so an edit of `tests/phases.txt` relabels without a relink (today phases.txt is a `LINK_DEPENDS` of every test target for this reason; inventory tests A11).
- [ ] Test names as ctest shows them today, so the names in `KNOWN-ISSUES.md` and the day files stay valid: the case name plus the executable's suffix: the flavor ones (` [asan]`, ` [tsan]`) and the variant ones (` [portable]`, ` [checks off]`, ` [no dSYM]`, ` [alloc count]`, ...; inventory tests F12); hidden cases (`[.]`) are not tests.
- [ ] Per-executable and per-flavor tag exclusion (`~[gpu]`, `~[x11]` and the others of today), as a `test_exclude_tags` key of the build file or its `[flavor.<name>]` section (inventory tests B43).
- [ ] Each case in its own process (`os::Process`), in parallel (`--jobs`), with the marker properties of the spec's table: timeout (killed and reported), environment, `lock=<name>` (the `display` and `build_tree` locks of today: never two holders at once); the working directory and environment ctest gives a test today (the build directory of the test, `ENGINE_TEST_TMP_DIR` and the test-tmp directories that are made at configure today, made by the runner instead; inventory engine #24); the death-test child protocol unchanged.
- [ ] Labels: the phase label from `tests/phases.txt` (the rules of `EnginePhaseMap.cmake`, ported: patterns, `test:` globs, the `flavors` lines), the flavor, the per-directory labels of today (`spatial`, `network`, `debug`, `engine_library`, ...), and the marker labels; `vsebuild test -L <regex>` and `-LE <regex>` with ctest's meaning.
- [ ] Results: passed, failed, skipped and timed-out counts, the failed names, the slowest ten; a failed test's output printed whole; everything kept in `build/vse-<configuration>/Testing/test-output.log`.
- [ ] On Windows the runner starts a test so that a Debug CRT assertion does not open a dialog (find what ctest does that a direct run does not, and do the same; `feedback_windows_tests_through_ctest`): written today, checked on Day 533.
- [ ] Equality with ctest for the Catch2 executables built so far (foundation, vendored, debug): `vsebuild test --list` against `ctest -N` with labels, per flavor: the same names and labels; then run under both: the same results.
- [ ] Today's CMake test properties of the executables built so far move onto marker lines in the test sources (`// vsebuild: ...`), or onto `[flavor]` keys for tag exclusions (moved here from Day 509; Day 520 does the non-Catch2 tests).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild test` lists, labels and runs every Catch2 case built so far with the same names, labels and results as ctest.

## Notes

- Written 2026-11-29 with the phase plan; split on Day 506 (Day 520 holds the other tests).

## Post-implementation code review

(To be filled in when the day is done.)
