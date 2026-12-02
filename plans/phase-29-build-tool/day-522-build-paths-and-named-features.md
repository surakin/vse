# Phase 29 / Day 522 — `build_paths.h` and the Named Build Features

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 521.

The facts that live in `CMakeLists.txt` as defines move to a generated header and to named features, so the scan needs no build file for them.

## Tasks

- [x] `build_paths.h`, generated into the build tree by both build systems during coexistence (CMake by `configure_file`, `vsebuild` by a built-in step), with one `inline constexpr` name per path the inventory found (`RENDERER_DEMO_ASSET_DIR`, `RHI_DEMO_ASSET_DIR`, `SCRIPT_DEMO_MINTED_DIR`, `SCRIPT_DEMO_DEV_DIR`, `TEXT_TEST_FONT_FILE`, `ENGINE_RHI_LSAN_SUPP`, `SETTINGS_FIXTURE_DIR`, `ENGINE_TEST_CRASH_DIR` (per target: a function of the target name), `ENGINE_RHI_GOLDEN_DIR`, ...); every use site moved from the define to the header; the 67 `target_compile_definitions` calls reduced to the ones that are not paths.
- [x] (the `engine_c` rows moved to Day 524, see Notes) Named features in the tool, each documented in the guide with what it sets: `engine_c` variants (`noimport` without the importer, the test extension, `ENGINE_C_UNLOAD_HOOK`, `ENGINE_C_WITH_IMPORTER`, `ENGINE_C_WITH_SCRIPT`), the RHI backend rule, `ENGINE_FORCE_DEBUG_CHECKS`/`SLOW_CHECKS`, JIT on or off; each one a small table entry, not a scripting hook.
- [x] The defines that remain (the feature defines of Day 512 and the named features) are listed in the guide with the targets they apply to.
- [x] Both builds compile the changed files; the comparison updated (the defines gone from both sides).
- [x] `config_access_check` and `file_access_check` still pass (the header is constants, not reads).
- [x] Built-program paths (`$<TARGET_FILE:...>` today: `DEBUG_TEST_PLUGIN_PATH`, `ENGINE_CRASH_EXTRACT_PATH`, `ENGINE_PROGRAM_*`, ...) come from `build_paths.h` too, and the target that uses one depends on the program being built first (inventory tests D5).
- [x] (`ENGINE_TEST_EXPECT_*` stays a CMake definition of the macOS tests, which vsebuild does not scan before the Mac days; the checks-off values are a `[variant]`) Per-flavor values (`ENGINE_TEST_EXPECT_ASAN`/`TSAN`, `ENGINE_DEBUG_CHECKS`/`SLOW_CHECKS` = 1 or 0 for the checks-off variants) through `[flavor.<name>]` sections of the build file (a section kind added to the spec's table), and `DOCGEN_CXX` as the configured compiler's path in `build_paths.h` (inventory tests D6, B29).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** No target needs a path define any more; `build_paths.h` comes from both builds; the named features replace the CMake variants, each documented.

## Notes

- Decisions of the day (the user, 2026-12-02: "everything, blind on Windows/macOS"): the table is `tools/vsebuild/build_paths.txt` (read by both build systems; `cmake/EngineBuildPaths.cmake`, `tools/vsebuild/rules/build_paths.*`); one header per flavor in `<build>/generated/<flavor>/`; `program` entries name the **plain** build (the programs tests start are not sanitized); the names are kept (`RENDERER_DEMO_ASSET_DIR`, ...) except where several defines named one path, which now share one name (`LIBERATION_SANS_FONT_FILE` for the ten font defines, `RENDERER_DEMO_ASSET_DIR` for `ENGINE_RENDERER_DEMO_ASSET_DIR`, ...); a per-target crash directory became `ENGINE_TEST_CRASH_ROOT` plus the test binary's own name, read from Catch2's run name by the listener; `uses`/`plain_uses` build keys make a target wait for the programs it reads by path; `prefix=` writes a sanitizer option (`suppressions=<file>`) that must be a constant. The C hosts of `tests/engine_library` cannot include a C++ header and keep their path definitions (listed in the guide).
- Moved: the named features of `engine_c` (the variants, `ENGINE_C_UNLOAD_HOOK`, the test extension, `ENGINE_C_WITH_IMPORTER`/`SCRIPT`) go to Day 524, where `engine_c` is built (the table of the guide has the rows that exist); `plain_uses = rhi_demo rhi_bench renderer_demo renderer_bench` joins `tests/debug/build.conf` on Day 523, when those programs build.
- Windows and macOS test files were edited without a build there (`KNOWN-ISSUES.md`).

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 7 findings; 4 fixed, 3 declined or kept.

- **Fixed (important):** a target with two `uses` kept only the last used program (and lost its own steps' outputs) as order-only inputs, because planning a used target reuses `cur_order_only_`; the used targets are now planned first and the list filled after. Regression test: "a target that uses two programs waits for both and for its own steps".
- **Fixed:** CMake's writer escaped no quote in a path (vsebuild's does); it does now. CMake's exclusion of `third_party/` was a regex on the source directory, which a path with `+` or `(` breaks; it is `cmake_path(IS_PREFIX ...)` now. `STATUS.md` updated.
- **Declined (important, not reproduced):** "`program` entries for the four demo programs are left out, so plain `debug_tests` does not compile under vsebuild": those programs have build files, `ENGINE_PROGRAM_RHI_DEMO` etc. are in vsebuild's header (checked in `build/vse-d519`), and `debug_tests` builds there. The missing build order is the `plain_uses` item in `KNOWN-ISSUES.md`.
- **Declined (nit):** the crash directory takes Catch2's run name: the listener is only used with the default name, and the name is the program's; kept. An unreadable (not missing) `build_paths.txt` looks like a fixture tree: `ReadWholeFile` does not tell the two apart, and the tree's own table is committed; kept. The flavor taken from the target-name suffix (`_asan`/`_tsan`) is the naming rule of every flavored target here; kept.

## Runs

- Plain: `ran 4828 of 13013 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 113 s` (the run widened to everything because `cmake/` and a `CMakeLists.txt` changed); its one failure, `module_deps_check` (`build_paths.h` unresolved), was fixed with a `system-include` line and passes.
- asan: `ran 4005 of 13013 tests (phases: all; flavors: asan; ...) in 181 s`, all passed.
- tsan: `ran 3629 of 13013 tests (phases: all; flavors: tsan; ...) in 254 s`, all passed.
- `ctest -L docs`: 13 of 13 passed. Gates and vsebuild checks (module_deps, platform_neutral, config/file/std/cmdline access, shared_unit, docs_phase, bootstrap, self_host, compare_cmake, test_runner): 121 of 121.
