# Phase 29 / Day 520 — The Test Runner: Other Tests and Test Properties

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 519.

About 240 tests are not Catch2 cases (the C hosts of `tests/engine_library`, the script and gate checks, the probes), and several properties and configure-time checks have no Catch2 shape: give each its form in the runner and the build file (inventory tests, sections C, E and F).

## Tasks

- [ ] Non-Catch2 tests: declared by their `test:` line in `tests/phases.txt` (extended by a `run:` field: the program, a target name, and its arguments) or by a `[test.<name>]` section of the directory's build file where the arguments need build paths; decide which form holds which and write it in the guide; the about 121 tests of `tests/engine_library`, 55 of `tests/test_phase_script`, 13 of `tests/phase_labels`, 20 of `tests/debug` and the others counted in the inventory.
- [ ] Output rules: `pass_regex`, `fail_regex` and `skip_regex` (about 70, 2 and 45 tests today) as marker items and test keys, with ctest's meaning (a pass pattern makes the exit code irrelevant unless `will_fail`; a fail pattern fails whatever the exit code; a skip pattern reports a skip); `will_fail` and `skip_return_code` (4 on every Catch2 test today: the runner's default for Catch2 cases) as in the spec's table, which gains the three pattern items.
- [ ] Stubs: a test that cannot exist in this configuration (a `--shared`-only program in a static tree, `engine_c_surface_tsan`) is listed and reported as skipped with its reason, so the test list is the same in every configuration (today `cmake -E echo "skipped: ..."`; inventory tests E36, E39).
- [ ] Soak forms: the marker item `soak_form` registers a second test `"<case><suffix> [soak]"` that runs the one case with `ENGINE_TEST_SOAK=1` and the `soak` label, beside the short form, as `engine_soak_catch_test` does today (the 9 soak forms; inventory tests A4, E13).
- [ ] Compile-fail checks at test time instead of configure time: `kind = compile_fail` with `cases = 0 1 2 ...` compiles a source once per case with `CASE=<n>` and passes when the compile fails with the expected message: the 18 ECS cases (`tests/ecs/compile_fail/`); and expected-failure builds of excluded targets (`windows_header_*`, `macos_header_*`, `macos_production_options_planted`) in the same form (inventory tests C7, C8, C9, C12).
- [ ] Header self-containment: `header_check = <globs>` generates one translation unit per header (`engine/rhi/*.h`, `engine/renderer/*.h`) into the test executable, regenerated when the header list changes (inventory tests C11).
- [ ] Odd builds of today, each a build-file key or a step rather than a special case in code: `tsan_canary` (built with ThreadSanitizer in the plain tree: a `sanitize = thread` key), `fp_contract_probe` compiled twice into one executable with its own options (`options` allowed in `tests/` with a reason comment, which the spec's table says), the stripped copy `debug_tests.stripped` (a `[step]` after the link, when `strip` is found), and the configure-time file operations (the fixture copy of `tests/phase_labels`, `not_a_library.so`, the `awk` link) as steps (inventory tests C1, C5, B14, D8).
- [ ] Equality with ctest for every test of the executables and programs built so far, per flavor: names, labels, properties; and the same results under both.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Every kind of test and property the CMake test layer has today has its form in the runner or the build file, and the tests built so far list and pass the same under both systems.

## Notes

- Written 2026-11-29 on Day 506, when the inventory split the test-runner day in two.

## Post-implementation code review

(To be filled in when the day is done.)
