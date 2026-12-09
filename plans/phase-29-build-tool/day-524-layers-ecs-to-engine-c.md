# Phase 29 / Day 524 — The Upper Layers: ECS to the C API

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 523.

Everything else in `engine/`, statically linked as the default build does.

## Tasks

- [x] `ecs`, `spatial`, `storage`, `database` (SQLite), `net`, `asset`, `asset_import`, `animation`, `physics`, `audio` (PipeWire or ALSA, the WAV and null devices), `script`, `script_physics`, `script_media`, `scene`, `engine_c` (static, with its variants: the named features of `engine_c` moved here from Day 522: `noimport`, the test extension, `ENGINE_C_UNLOAD_HOOK`, `ENGINE_C_WITH_IMPORTER`, `ENGINE_C_WITH_SCRIPT`, each a row in the guide's "Named features"): built under `vsebuild` in every flavor, unity on and off, Clang and GCC.
- [x] Their tests (`tests/ecs`, `spatial`, `storage`, `database`, `net`, `asset`, `animation`, `physics`, `audio`, `audio_physics`, `script`, `script_physics`, `script_media`, `script_demo`, `scene`, `model_viewer`) listed equal to ctest's and run under both with the same results, the soak tests once with `--soak`; the physics state hashes equal (the floating-point flags check: `physics_fp_flags_check` still runs as a CMake script; the flags themselves compared by the comparison).
- [x] The comparison clean for these layers.
- [x] The `build.conf` files of these layers' test directories that need more (`tests/ecs` with `game/ecs_bench` and the allocation counter, `tests/net` with its `_sockets` executables, `tests/asset` with `tools/asset_mint` sources, `tests/physics`, `tests/script*`, `tests/engine_c`, ...; inventory tests B10, B14, B17, B18, D1, D2), and their marker lines (moved here from Day 509).
- [ ] Moved from Day 520, which built the runner but had no such targets to check them on: `kind = compile_fail` with `cases` (the 18 ECS cases of `tests/ecs/compile_fail/`, one compile per case with `CASE=<n>` that passes when it fails as expected; the expected-failure builds `windows_header_*`, `macos_header_*`, `macos_production_options_planted`; inventory tests C7, C8, C9, C12), `fp_contract_probe` of `tests/physics` (compiled twice into one executable with its own `options`, C5), the configure-time file operations of `tests/engine_library` and `tests/phase_labels` (the fixture copy, `not_a_library.so`, the `awk` link) as `[step]`s, and the stripped copy `debug_tests.stripped` (a step after the link, when `strip` is found; inventory tests B14, D8); and the `[test.<name>]` declarations of the programs that become buildable on Days 523 to 526, with the equality run against ctest.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Every engine module builds statically under `vsebuild`, and every engine test lists and passes the same under both systems.

## Notes

- Done of the Day 520 items: `kind = compile_fail` for the 18 ECS cases (one test per case, labelled `compile_fail`, `testopt:` line in `tests/phases.txt` because CMake runs them at configure time). Not done, moved to `KNOWN-ISSUES.md`: the `windows_header_*`/`macos_header_*` expected-failure builds (other machines), `fp_contract_probe` as a variant, the `[step]`s for `tests/engine_library`, `tests/phase_labels` and `debug_tests.stripped` (a step runs a program target only).
- Scoped run: `ran 3086 of 13022 tests (phases: 0 1 3 6 12 17 18 19 20 22 23 25 26 27 29; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 103 s`, 100% passed. `test_runner_check`: 11380 tests, 94 executables equal to ctest's. The sanitizer and soak runs were not repeated after the last edits (see KNOWN-ISSUES).

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 6 findings (1 important, 5 nits).
- Important (CMake unity build of `tests/foundation` after the `x11_disable.h` change): checked, not a defect: the full CMake build (unity) and the `check-nounity` build of `foundation_tests` both build clean.
- Fixed: `testopt:` line moved to the Phase 17 section of `tests/phases.txt`; `ActionIsDown` renamed `ActionQuery`; the guide says `sources` goes before `more_sources`.
- Declined: the compile-fail pass rule is `error` in the output with case 0 as the control (a case-specific diagnostic would need edits to the 18 sources); `soak_label` stays on the plain soak form, as the marker's definition says.
