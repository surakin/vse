# Phase 29 / Day 515 — `vsebuild compare-cmake` and the Foundation Layers

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 514.

The first layer built by both systems from the same tree, compared command by command.

## Tasks

- [ ] `vsebuild compare-cmake <cmake build dir>` (Day 506's rules): normalizes both `compile_commands.json` files and the CMake link lines (`ninja -C <dir> -t commands` during coexistence), and lists: files only one side compiles, files whose flags differ (the differing flags shown), executables whose set of object files (by source path) or system libraries differs; exit non-zero when a difference is not listed.
- [ ] `tools/vsebuild/cmake_differences.txt`: one line per intended difference, `<kind>|<path or target>|<reason>` (expected first entries: the foundation's four CMake libraries are map modules; the tool's own unity batching); a stale entry fails, like the gates' allow lists; the file is deleted on Day 537.
- [ ] Build `base`, `os`, `mem`, `log`, `containers`, `string`, `math`, `bytes`, `io`, `sync`, `cstr`, `lang`, `settings` (not yet `debug`: it needs libbacktrace and sentry, Day 517) with `vsebuild` in plain, asan and tsan, unity on and off, Clang and GCC; run the comparison with unity off for both compilers; fix the tool until the only differences are listed ones.
- [ ] `compare_cmake_check` (ctest, phase 29, labelled to run only where both trees exist): runs the comparison for the layers moved so far; each later layer day extends its list of targets.
- [ ] The tool's guide page gets the comparison's command and its file format.
- [ ] Find why CMake's first no-change build after a clean build takes 19.5 s (Day 506's baseline: later ones take 50 ms) and record it in the spec's Appendix B, so the speed comparison measures like with like.
- [ ] The `build.conf` files of the foundation's test directories that need more than the scan gives (extra include directories, sources from outside the directory, several executables in one directory as `[variant]` sections: `tests/foundation`, `tests/io`, `tests/types` with its portable variant, ...; inventory tests B2, B4, D1, D2), so their executables build under `vsebuild` (moved here from Day 509).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** The foundation layers below `debug` build under `vsebuild` in every flavor and both unity modes with both compilers, and the comparison with CMake is clean apart from listed differences.

## Notes

- **Differences Day 509 found between the scan and the CMake targets** (libraries and programs under engine/, game/, tools/), for `cmake_differences.txt`: the foundation's `foundation_base`, `_io`, `_debug`, `_settings` are the map modules `base`, `os`, `mem`, `log`, `math`, `string`, `io`, `os_services`, `debug`, `settings`; `rhi/null` and `game/common` are libraries of their own (CMake compiles them into `rhi` and into their users); a program module's other files form `<dir>_lib` for every program (CMake has one only for some: the scan adds `asset_mint_lib`, `container_bench_lib`, `crash_extract_lib`, `ecs_bench_lib`, `script_demo_lib`); names: `renderer_demo_mint` is `renderer_demo_mint_assets` (after its file), `render_features_lib` is `render_features_demo_lib` (after its directory), `vsebuild_graph` is `tools_vsebuild_graph` (after its module); `engine_c_noimport` is a variant (Day 522). The test programs were not compared on Day 509.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
