# Phase 29 / Day 528 — The Gates in C++ (Part 2)

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 527.

The rest of the `tools/*/check.cmake` gates.

## Tasks

- [x] Ported the same way: `abi_check` (the snapshot compare and update modes), `asset_boundary_check`, `json_boundary_check`, `luajit_boundary_check`, `sqlite_boundary_check`, `database_sql_check`, `docs_phase_check`, `signal_safety_check`, `settings_fixtures_check` (its ctest is `settings_fixtures`), `ui_widget_style_check`, the two tool test scripts `tools/asset_mint/check_mint.cmake` and `tools/crash_extract/tool_test.cmake`, and any gate the inventory found that the list above misses.
- [x] After this day no file under `tools/` is a `.cmake` script (checked by a `find`, recorded); the `module_deps_check` allow list and the others still have their entries and reasons.
- [x] `CLAUDE.md` sections that name a gate's `check.cmake` updated to the program.
- [x] The gates' fixture `CMakeLists.txt` files (41 under `tools/module_deps_check/`, 8 for the boundary gates) are planted inputs for rules that read CMake; they stay until Day 537 removes those rules and then become `build.conf` fixtures (inventory tools D).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Progress (2026-12-04):** ten gates (`abi_check` with its `--exports`/`--library`/`--nm`/`--dumpbin`/`--previous`/`--git-root`/`--c-header` options, the json, sqlite, luajit and asset boundary gates, `database_sql_check`, `docs_phase_check`, `signal_safety_check`, `settings_fixtures_check`, `ui_widget_style_check`) and the two tool tests (`tools/asset_mint_check`, `tools/crash_extract_check`, over `gate_support/tool_test.h`) are C++ programs; each gate gave the same report as its script on the tree, the fixtures and tricky trees. `find tools -name "*.cmake"` prints nothing. `module_deps_check` has its own module and build file. Not ported: the `abi_check_library*` tests and the C11 check of `header_not_c` under vsebuild (KNOWN-ISSUES.md). No CLAUDE.md section named a gate's `check.cmake`. Builds: Clang unity, Clang unity off and GCC clean. Scoped run: `ran 3266 of 13033 tests (phases: 3 4 5 6 7 9 10 11 12 15 19 20 22 23 27 29; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 194 s`.

**Done:** Every gate under `tools/` is a C++ program with identical output, and no `.cmake` script is left under `tools/`.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over `238bcf85..HEAD` (2026-12-04) gave six findings, all nits; no behavioral regression in the ports.

- **Fixed:** the empty C file of the `cl` path of `abi_check` is written under the temporary directory and a failed write is reported (it was the current directory, unchecked); `crash_extract_check` fails on any `.partial` or `.tmp` name left in the work directory (it looked for one name); the tool tests and `abi_check` have `timeout=120`; KNOWN-ISSUES.md has the entry the comments point to; this section, the checked tasks and STATUS.md are written.
- **Declined:** an unreadable explicit `--allowlist` stays an empty list, because the scripts read it so and the day's rule is identical output (recorded in KNOWN-ISSUES.md).
