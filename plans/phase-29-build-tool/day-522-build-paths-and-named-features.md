# Phase 29 / Day 522 — `build_paths.h` and the Named Build Features

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 521.

The facts that live in `CMakeLists.txt` as defines move to a generated header and to named features, so the scan needs no build file for them.

## Tasks

- [ ] `build_paths.h`, generated into the build tree by both build systems during coexistence (CMake by `configure_file`, `vsebuild` by a built-in step), with one `inline constexpr` name per path the inventory found (`RENDERER_DEMO_ASSET_DIR`, `RHI_DEMO_ASSET_DIR`, `SCRIPT_DEMO_MINTED_DIR`, `SCRIPT_DEMO_DEV_DIR`, `TEXT_TEST_FONT_FILE`, `ENGINE_RHI_LSAN_SUPP`, `SETTINGS_FIXTURE_DIR`, `ENGINE_TEST_CRASH_DIR` (per target: a function of the target name), `ENGINE_RHI_GOLDEN_DIR`, ...); every use site moved from the define to the header; the 67 `target_compile_definitions` calls reduced to the ones that are not paths.
- [ ] Named features in the tool, each documented in the guide with what it sets: `engine_c` variants (`noimport` without the importer, the test extension, `ENGINE_C_UNLOAD_HOOK`, `ENGINE_C_WITH_IMPORTER`, `ENGINE_C_WITH_SCRIPT`), the RHI backend rule, `ENGINE_FORCE_DEBUG_CHECKS`/`SLOW_CHECKS`, JIT on or off; each one a small table entry, not a scripting hook.
- [ ] The defines that remain (the feature defines of Day 511 and the named features) are listed in the guide with the targets they apply to.
- [ ] Both builds compile the changed files; the comparison updated (the defines gone from both sides).
- [ ] `config_access_check` and `file_access_check` still pass (the header is constants, not reads).
- [ ] Built-program paths (`$<TARGET_FILE:...>` today: `DEBUG_TEST_PLUGIN_PATH`, `ENGINE_CRASH_EXTRACT_PATH`, `ENGINE_PROGRAM_*`, ...) come from `build_paths.h` too, and the target that uses one depends on the program being built first (inventory tests D5).
- [ ] Per-flavor values (`ENGINE_TEST_EXPECT_ASAN`/`TSAN`, `ENGINE_DEBUG_CHECKS`/`SLOW_CHECKS` = 1 or 0 for the checks-off variants) through `[flavor.<name>]` sections of the build file (a section kind added to the spec's table), and `DOCGEN_CXX` as the configured compiler's path in `build_paths.h` (inventory tests D6, B29).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** No target needs a path define any more; `build_paths.h` comes from both builds; the named features replace the CMake variants, each documented.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
