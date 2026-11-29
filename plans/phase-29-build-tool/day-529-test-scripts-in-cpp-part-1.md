# Phase 29 / Day 529 — The Test-Side CMake Scripts in C++ (Part 1)

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 528.

About sixty `.cmake` files under `tests/`, `shaders/` and `cmake/` are tests or checks run by ctest; port the first half.

## Tasks

- [ ] Ported to C++ programs (or to Catch2 tests where they test engine behaviour): `tests/engine_library/*.cmake` (`abi_snapshot_check`, `abi_snapshot_update`, `check_option`, `engine_h_coverage`, `install_consumer` (finished on Day 531 with the install), ...), `tests/debug/*.cmake` (`check_backend_lists`, `check_no_network` and its macOS and Windows forms), `tests/audio/check_audio_backend_lists.cmake`, `tests/physics/fp_flags_check.cmake` and `cmake/EngineFpCheck.cmake` (the compile flags it checks now come from the tool's `compile_commands.json`), `shaders/check.cmake`, `shaders/portability.cmake` (`shaders_portability`) and the naming functions of `shaders/names.cmake` it shares.
- [ ] Each keeps its test name, phase and labels; each is run under both systems with the same result before the script is deleted.
- [ ] A check that inspected CMake's own state (a cache variable, an option's effect) checks the tool's equivalent (`vsebuild configure` output, the choices file); recorded per check.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** The first half of the test-side scripts are C++ with the same results, and their `.cmake` files are deleted.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
