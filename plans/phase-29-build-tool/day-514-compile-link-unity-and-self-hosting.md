# Phase 29 / Day 514 — Compile and Link Rules, Unity Builds, `compile_commands.json` and Self-Hosting

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 513.

Turn a target set into real compile, archive and link commands, and let the tool build itself.

## Tasks

- [ ] `tools/vsebuild/rules/`: per toolchain family the compile command (language, zone options, warnings, defines, include directories, flavor options, `-MD -MF` or `/showIncludes`, PIC when `--shared`), the archive command (`ar`/`llvm-ar`, `lib.exe`, `libtool -static`), the executable link (libraries in dependency order, system libraries, flavor runtimes, `-Wl,--start-group` only if a cycle exists, which the graph forbids), response files beyond a length limit.
- [ ] Debug information and the build types of the presets (debug by default), `--split-debug-info` (`-g` and `scripts/split-debug.sh` run after the link, as CMake does; inventory engine #12), the asan and tsan options as `cmake/EngineCompilerOptions.cmake` and `EngineFlavorTargets.cmake` set them; library and program names with the flavor suffix (`_asan`, `_tsan`).
- [ ] Unity translation units: per target, its sources sorted by path, in batches of 16 (the batch size the CMake build uses), C and C++ and Objective-C++ kept apart, written to the build tree only when their content changes (so a no-change build compiles nothing); the `SKIP_UNITY_BUILD_INCLUSION` exceptions listed in `KNOWN-ISSUES.md` carried over by a build file key.
- [ ] `vsebuild compdb` and every configure write `compile_commands.json` (unity off: one entry per source; unity on: one per source too, with the flags its unity file uses, which is what an editor needs) at `build/vse-<configuration>/compile_commands.json`, and a link at the repo root only when asked (`--link-root`).
- [ ] **Self-hosting:** `vsebuild build vsebuild` builds the tool from the scan (with the crash layer, like any program); `self_host_check` (ctest, phase 29): the bootstrapped tool and the self-built tool produce the same plan for the `linux` configuration (`vsebuild build --dry-run --plan-digest` prints a hash of every command; equal digests).
- [ ] Tests: command lines for each family from fixture toolchains (golden text), unity batching (stable under adding a file at the end; a change to one file's flags splits it out), response files.
- [ ] Link details of today: `-Wl,--build-id` on every Linux link; objects named by their source path, and the macOS refusal of two sources with the same file name in one library (`libtool` archives by base name) kept as a scan error; module libraries (`debug_test_plugin`: `MODULE` on Linux and Windows, a dylib on macOS, default visibility, never unity-built); on Windows `clang_rt.builtins-x86_64.lib` for clang-cl (`__int128` division), `/STACK`, the runtime library choice and `engine.manifest` embedded with `mt.exe` into every executable, written from the inventory and proven on Day 533 (inventory engine #36, #48, #51, #53; tests C3; tests 532 rows).
- [ ] Per-flavor build targets: `vsebuild build --flavor asan` builds what `engine_tests_<flavor>` builds today, and the flavor-target list `test-phase.sh` reads (`engine_flavor_targets.txt`) has its equivalent (inventory engine #59, tests A14).
- [ ] The build state keeps a record for every output it ever built (the executor cannot tell a whole tree's graph from a part of it): once `vsebuild build` knows the tree's full graph, drop the records of outputs no longer in it when the state is compacted (from Day 513's review), with a test that a removed source's record is gone after the next build.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** The tool builds itself through its own scan and rules, its plan equals the bootstrapped tool's, and `compile_commands.json` is written for every configure.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
