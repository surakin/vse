# Phase 29 / Day 527 — The Gates in C++ (Part 1) and the Gate Support Library

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 526.

The checks written as CMake scripts become C++ programs; first the shared support and half of the `tools/*/check.cmake` gates.

## Tasks

- [x] `tools/gate_support/` (a library for the gates, built on the foundation and on `tools/vsebuild/graph` where a gate needs includes): scan a tree with excludes, read an allow list `path|...|reason` (a reason required, a stale entry fails), report `file:line: message` in the scripts' format, exit codes as today.
- [x] **Regular expressions:** the foundation has none (`plans/future/foundation-regex.md`, written down 2026-11-29). Port each gate with direct C++ tests (prefixes, tokens, character classes) where they are as clear as the CMake regex; if a gate truly needs regexes, stop and schedule the foundation regex module first (a day inserted before this one), never a private matcher in the gate. None of the eleven needed one: each rule became direct C++ (prefix and token tests, character classes, the scripts' backtracking worked out by hand and checked by the comparisons below); no private matcher exists.
- [x] Ported, each with the same name, arguments, messages and allow list, each run on its planted fixtures and on the tree with output identical to the script's before the script is deleted: `std_usage_check`, `file_access_check`, `config_access_check`, `cmdline_access_check`, `shared_unit_check`, `shared_state_check`, `platform_neutral_check`, `rhi_boundary_check`, `net_access_check`, `raw_new_check`, `container_use_check` (the eleven with the most callers first; the exact split between Days 527 and 528 follows the inventory).
- [x] Each ported gate's ctest switches to the program and its `vsebuild test` entry exists; a gate that read `CMakeLists.txt` files reads build files and the scan's result instead (recorded per gate). Recorded: none of the eleven read a `CMakeLists.txt` (they scan sources), so none changed what it reads; `shared_unit_check`'s one test that wrote a units file at configure time reads `fixtures/units_missing_alias.txt`.
- [x] Speed of each gate recorded against the script's. Wall time on this tree (2252 files, the program in the default debug build, the script under `cmake -P`): std_usage 5.4 s → 2.9 s, file_access 9.3 → 4.5, config_access 5.2 → 2.0, cmdline_access 7.7 → 2.5, shared_unit 16.4 → 6.2, shared_state 2.0 → 0.7, platform_neutral 6.8 → 5.7, rhi_boundary 9.4 → 1.6, net_access 14.4 → 3.5, raw_new 9.0 → 3.4, container_use 4.8 → 0.8. (An optimized build is faster still; the sum of the eleven is 90 s as scripts and 34 s as programs.)
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Progress (2026-12-03):** `tools/gate_support` and `std_usage_check` are done: the program's report equals the script's on the tree, the five fixture trees and a tree of tricky lines (comments, literals, `::`, member calls; the same 12 problems), 4.8 s against the script's 17.9 s (debug build); the ctest names are unchanged and `vsebuild test -L types` runs its 8 tests; the comparison against CMake is clean (3652 compiles, 197 links, four trees). The other ten gates follow.

**Done:** Eleven gates are C++ programs with output identical to their scripts on the tree and their fixtures, and their scripts are deleted.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)

Progress (second stretch): `file_access_check`, `config_access_check` and `cmdline_access_check` are C++ programs too (`gates::AllowList`, `CodeOptions`, `HasCall` added to `gate_support`); each gave the same report as its script on the tree, the planted fixtures, the stale and no-reason allow lists and a hand-written tricky file, and its `check.cmake` is deleted. Seven gates remained then.

Progress (third stretch): `net_access_check` and `raw_new_check` are C++ programs too, with identical reports on the tree, the fixtures and hand-written tricky files; their scripts are deleted. `container_use_check` followed (it keeps its own comment order, as its script read comments differently from the others). `rhi_boundary_check` followed (own allow-list rules: exact paths that must exist). `shared_state_check` followed (the script's odd comment and brace reading is kept: the program reads the `<SEMI>`-tagged text like the script; compared on the tree with an empty allow list, 5 problems each, and on a 21-problem tricky header). `shared_unit_check` followed (its test that wrote a units file at configure time reads `fixtures/units_missing_alias.txt` now). Section names of `build.conf` are at most 31 characters: the longer test names use `ctest_name=`. `gates::ListSources` now sorts each directory's files by whole path like `file(GLOB_RECURSE)` (`a-b/x.h`, `a.h`, `a/b.h`), which the walk order did not. One gate remains: `platform_neutral_check`.
