# Phase 29 / Day 528 — The Gates in C++ (Part 2)

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 527.

The rest of the `tools/*/check.cmake` gates.

## Tasks

- [ ] Ported the same way: `abi_check` (the snapshot compare and update modes), `asset_boundary_check`, `json_boundary_check`, `luajit_boundary_check`, `sqlite_boundary_check`, `database_sql_check`, `docs_phase_check`, `signal_safety_check`, `settings_fixtures_check` (its ctest is `settings_fixtures`), `ui_widget_style_check`, the two tool test scripts `tools/asset_mint/check_mint.cmake` and `tools/crash_extract/tool_test.cmake`, and any gate the inventory found that the list above misses.
- [ ] After this day no file under `tools/` is a `.cmake` script (checked by a `find`, recorded); the `module_deps_check` allow list and the others still have their entries and reasons.
- [ ] `CLAUDE.md` sections that name a gate's `check.cmake` updated to the program.
- [ ] The gates' fixture `CMakeLists.txt` files (41 under `tools/module_deps_check/`, 8 for the boundary gates) are planted inputs for rules that read CMake; they stay until Day 537 removes those rules and then become `build.conf` fixtures (inventory tools D).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Every gate under `tools/` is a C++ program with identical output, and no `.cmake` script is left under `tools/`.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
