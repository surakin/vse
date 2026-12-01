# Phase 29 / Day 514 — Compile and Link Rules, Unity Builds, `compile_commands.json` and Self-Hosting

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 513.

Turn a target set into real compile, archive and link commands, and let the tool build itself.

## Tasks

- [x] `tools/vsebuild/rules/`: per toolchain family the compile command (language, zone options, warnings, defines, include directories, flavor options, `-MD -MF` or `/showIncludes`, PIC when `--shared`), the archive command (`ar`/`llvm-ar`, `lib.exe`, `libtool -static`), the executable link (libraries in dependency order, system libraries, flavor runtimes, `-Wl,--start-group` only if a cycle exists, which the graph forbids), response files beyond a length limit.
- [x] Debug information and the build types of the presets (debug by default), `--split-debug-info` (`-g` and `scripts/split-debug.sh` run after the link, as CMake does; inventory engine #12), the asan and tsan options as `cmake/EngineCompilerOptions.cmake` and `EngineFlavorTargets.cmake` set them; library and program names with the flavor suffix (`_asan`, `_tsan`).
- [x] Unity translation units: per target, its sources sorted by path, in batches of 16 (the batch size the CMake build uses), C and C++ and Objective-C++ kept apart, written to the build tree only when their content changes (so a no-change build compiles nothing); the `SKIP_UNITY_BUILD_INCLUSION` exceptions listed in `KNOWN-ISSUES.md` carried over by a build file key.
- [x] `vsebuild compdb` and every configure write `compile_commands.json` (unity off: one entry per source; unity on: one per source too, with the flags its unity file uses, which is what an editor needs) at `build/vse-<configuration>/compile_commands.json`, and a link at the repo root only when asked (`--link-root`).
- [x] **Self-hosting:** `vsebuild build vsebuild` builds the tool from the scan; `self_host_check` (ctest, phase 29): the bootstrapped tool and the self-built tool produce the same plan for the `linux` configuration (`vsebuild build --plan-digest` prints a hash of every command; equal digests). *Amended during the day:* the tool links `settings`, which links `debug` (`settings.cpp` includes `debug/crash_state.h`), and a unity object of `debug` carries the whole crash layer, whose libbacktrace and sentry-native build files are Day 517's. Until then the self-built tool is built in a tree configured `--unity off`, where the static link takes only the `debug` objects the tool uses (as `bootstrap.cpp` does); Day 517 builds it in a unity tree with the crash layer.
- [x] Tests: command lines for each family from fixture toolchains (golden text), unity batching (stable under adding a file at the end; a change to one file's flags splits it out), response files.
- [x] Link details of today: `-Wl,--build-id` on every Linux link; objects named by their source path, and the macOS refusal of two sources with the same file name in one library (`libtool` archives by base name) kept as a scan error; module libraries (`debug_test_plugin`: `MODULE` on Linux and Windows, a dylib on macOS, default visibility, never unity-built); on Windows `clang_rt.builtins-x86_64.lib` for clang-cl (`__int128` division), the runtime library choice and `engine.manifest` embedded with `mt.exe` into every executable, written from the inventory and proven on Day 533 (inventory engine #36, #48, #51, #53; tests C3; tests 532 rows). *Amended:* `/STACK:8388608` is only `debug_tests`' (its build file's `options`), so it moves to Day 517.
- [x] Per-flavor build targets: `vsebuild build --flavor asan` builds what `engine_tests_<flavor>` builds today, and the flavor-target list `test-phase.sh` reads (`engine_flavor_targets.txt`) has its equivalent (inventory engine #59, tests A14).
- [x] The build state keeps a record for every output it ever built (the executor cannot tell a whole tree's graph from a part of it): once `vsebuild build` knows the tree's full graph, drop the records of outputs no longer in it when the state is compacted (from Day 513's review), with a test that a removed source's record is gone after the next build.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** The tool builds itself through its own scan and rules, its plan equals the bootstrapped tool's, and `compile_commands.json` is written for every configure.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").
- Done 2026-12-01 on Linux. `tools/vsebuild/rules/`: `commands.{h,cpp}` (compile, archive and link lines per family, file
  names, flavor suffixes, response files) and `plan.{h,cpp}` (targets to a finalized `BuildGraph`: unity batches, objects,
  archives, links in dependency order, `mt.exe` and `split-debug.sh` as post commands, the compile db, the flavor-target
  list, the tree's known outputs, the plan digest). The executor gained post commands (`BuildNode::post_commands`, part
  of the hash) and removes a rename's temporary before a run; the build state gained `Retain`, and `RunBuild` drops the
  records of outputs not in `ExecOptions::known_outputs`. The scan records each target's compile include directories
  (`Target::compile_include_dirs`). `vsebuild build` and `vsebuild compdb` are available; configure writes
  `compile_commands.json`.
- `vsebuild build vsebuild` in a fresh `--unity off` tree: 119 commands in about 3 s on this machine, a second build 0 ran;
  `self_host_check` (bootstrap, configure, self-build, equal digests, up-to-date rebuild) about 16 s, so not labelled
  `soak`. In the default unity tree the tool compiles but does not link yet (the crash layer's libraries are Day 517's;
  plan amended above).
- Found on the way: `engine/foundation/io/directory_watcher_unsupported.cpp` was dead (every platform has its own
  watcher, CMake compiles it nowhere) and the scan compiled it beside the Linux watcher: deleted. The tool's unity batch
  joined `plan.cpp` and `scan.cpp`, which both had a file-local `Concat`: moved to `common.h` (unity rule, step 2).
- The `/STACK` option moved to Day 517 (it is `debug_tests`' only).

## Runs

- Before the review: plain `ran 1563 of 12840 tests (phases: 0 1 2 3 4 5 6 7 9 10 11 12 29; flavors: plain; display:
  included; crash tests: excluded; soak: excluded) in 67 s`, asan `ran 1018 of 12840`, tsan `ran 738 of 12840`, all
  passed (the deleted `io` file widens the selection to the phases of `engine/foundation/io`).
- After the review's fixes: plain `ran 1564 of 12841 tests (phases: 0 1 2 3 4 5 6 7 9 10 11 12 29; flavors: plain;
  display: included; crash tests: excluded; soak: excluded) in 58 s`, asan `ran 1019 of 12842 tests (...; flavors: asan;
  ...) in 38 s`, tsan `ran 739 of 12843 tests (...; flavors: tsan; ...) in 16 s`, all passed; `ctest -L docs` 13 of 13;
  `vsebuild_tests`, `vsebuild` clean with Clang, GCC (`build/check-gcc`) and unity off (`build/check-nounity`).

## Post-implementation code review

`/code-review high` over the day's uncommitted diff: 9 findings (5 important, 4 nits), all fixed, each with a regression
test shown to fail without the fix.

1. **Important: no `-I` for headers outside the scanned trees** (`shaders/*.spv.inc`, `include/engine/engine_c.h`,
   `third_party/`): the scan recorded an include's directory only when the header was a scanned file. Fixed: a file keeps
   the directories of its includes found outside the scanned trees; the scan fixture gained `shaders/glow.spv.inc` and
   the scan's description prints each target's compile include dirs (`expected-*.txt` updated).
2. **Important: `vsebuild configure --link-root` failed** ("unknown choice"). Fixed: `link-root` is a configure option
   that `ApplyOption` skips like `root`, `build-dir` and `fresh` (`toolchain_test.cpp` checks all four).
3. **Important: a `--config` that does not match `--build-dir`'s tree was not refused** (the check could never be true).
   Fixed; `self_host_check` builds with `--config windows-msvc` against its linux tree and expects exit 2.
4. **Important: `--flavor all` with named targets failed on a flavor a target lacks.** Fixed: `PlanRequest::all_flavors`;
   each named target is built in the flavors it has, refused only when none remains (`rules_test.cpp`).
5. **Important: configure probed with a relative build directory** (cached paths such as the Windows Vulkan header copy
   would be relative to the directory configure ran in). Fixed: configure makes the root and build tree absolute first;
   `self_host_check` configures from another directory with a relative `--build-dir`.
6. **Nit: a post command killed by the same Ctrl-C counted as a failure, and a signal was described as an exit status.**
   Fixed: a failed post command while a stop is pending is a stop; one helper describes exits (`ended by signal N`).
   The new executor case covers a post command that runs, one that fails and one ended by a signal; the stop race itself
   has no test (it needs the signal to land before the wait notices the stop).
7. **Nit: an edited `scripts/split-debug.sh` did not rerun the split.** Fixed: the script is an input of the link
   (`rules_test.cpp`).
8. **Nit: Windows response files were quoted with GCC's rules.** Fixed: the Microsoft C runtime's rules (backslashes
   doubled before a quote and before the closing quote; `rules_test.cpp`).
9. **Nit: `build`, `compdb` and `--plan-digest` rewrote `vsebuild.conf` and `configured.txt` every time.** Fixed: written
   only when changed (`self_host_check` compares their times across a build). Not changed: a stale configure cache is
   still asked again by `--dry-run` and `--plan-digest`, because a plan from stale answers would be wrong.
