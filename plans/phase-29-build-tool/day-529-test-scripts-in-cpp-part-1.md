# Phase 29 / Day 529 — The Test-Side CMake Scripts in C++ (Part 1)

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 528.

About sixty `.cmake` files under `tests/`, `shaders/` and `cmake/` are tests or checks run by ctest; port the first half.

## Tasks

- [x] Ported to C++ programs (or to Catch2 tests where they test engine behaviour): `tests/engine_library/*.cmake` (`abi_snapshot_check`, `abi_snapshot_update`, `check_option`, `engine_h_coverage`, `install_consumer` (finished on Day 531 with the install), ...), `tests/debug/*.cmake` (`check_backend_lists`, `check_no_network` and its macOS and Windows forms), `tests/audio/check_audio_backend_lists.cmake`, `tests/physics/fp_flags_check.cmake` and `cmake/EngineFpCheck.cmake` (the compile flags it checks now come from the tool's `compile_commands.json`), `shaders/check.cmake`, `shaders/portability.cmake` (`shaders_portability`) and the naming functions of `shaders/names.cmake` it shares.
- [x] Each keeps its test name, phase and labels; each is run under both systems with the same result before the script is deleted.
- [x] A check that inspected CMake's own state (a cache variable, an option's effect) checks the tool's equivalent (`vsebuild configure` output, the choices file); recorded per check.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** The first half of the test-side scripts are C++ with the same results, and their `.cmake` files are deleted.

## Progress (2026-12-04)

Five programs over `tools/gate_support`, each its own module, replace fifteen scripts; every one gave its script's report on the real tree and on every fixture
(the scripts recovered with `git show HEAD:`) before the script was deleted:

- `backend_lists_check` (`--kind debug|audio`): `check_backend_lists.cmake`, `check_audio_backend_lists.cmake`; tests `debug_backend_lists*`, `audio_backend_lists*`.
- `no_network_check` (`--kind elf|macho|coff`): the three `check_no_network*.cmake`; tests `debug_no_network_*` and the canned-output cases (`--text`). `tool_test.h`'s `RunTool` can search the PATH.
- `engine_library_check`: `abi_snapshot_check`, `abi_snapshot_update`, `check_option`, `engine_h_coverage`, and (named on Day 530, done here with the same program) `tutorial_doc_check` and `ios_header_check`; `install_consumer` waits for Day 531.
- `shaders_check` (`--mode check|portability`): `shaders/check.cmake` and `portability.cmake`; the naming of `names.cmake` is in the program (it stays for the CMake `shaders` target).
- `fp_flags_check`: `fp_flags_check.cmake` and `fp_flags_planted.cmake`; the planted CMake variable became two planted compile databases (`tests/physics/fixtures/`), and `--compile-commands` reads a tree's `compile_commands.json` (the control probe's entry, `-DFP_PROBE_NAME=ProbeControl`, may contract on purpose).

CMake's state, per check: `engine_shared_option` reads the choices file (`vsebuild.conf`, `shared = off`) under `vsebuild` and `CMakeCache.txt` under CMake, and the default the root `CMakeLists.txt` declares until Day 538; `fp_flags_check` reads `compile_commands.json` instead of `CMAKE_*_FLAGS`; the others inspected nothing of CMake's.
`vsebuild test` gained `${exe:<target>}` in a test's arguments (the executable of a target in the flavor its name gives) for the no-network tests of the test executables. Section names over 31 characters use `ctest_name=`.
Both systems: ctest ran every converted test (passed); `vsebuild test 7` ran the 17 debug tests and the gates of phase 7 (25 of 25 passed after fixing a doubled backslash in `platform_neutral_planted_count`); the engine-library, shader, audio and physics tests ran under `vsebuild` by hand with the sections' arguments.
Left as CMake until Day 538 (KNOWN-ISSUES.md): `mint_resources_data.cmake`, `names.cmake`, `EngineFpCheck.cmake`, `install_consumer.cmake` (Day 531).

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

Run: `ran 4836 of 13033 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 228 s` (3 failures, fixed: two real, one overlapping run; the failing subset and the vsebuild checks then passed, 109 of 109).

`/code-review high`: nine findings: two Windows `build.conf` test sections without their `pass_regex`, the Windows dump tool and the `slangc` install locations not found by the programs, a stale-comment section, short strings in the COFF scan, an unclosed `${exe:` and the STATUS entry, all fixed; two declined and recorded in KNOWN-ISSUES.md (the configure-time fp function and linker flags, stderr joined with stdout).
