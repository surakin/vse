# Phase 29 / Day 509 — The Scan, the Optional Build File and `vsebuild explain`

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 508.

From the tree to a list of targets: what the tool decides by itself, and how a `build.conf` changes it.

## Tasks

- [ ] `tools/vsebuild/scan/`: `ScanTree(root, map, platform) -> TargetSet`: a library per map module (its files, minus platform directories of other platforms); a program per file with an entry point (`main`, `wmain`, `ENGINE_WINDOWED_PROGRAM`, `wWinMain`; found by a scan of the file, the rules in the guide; the subsystem comes from the source, below) named after its directory, or after its file when the directory has several; a Catch2 test executable per test directory from its files without an entry point, and a program per file with one; `.mm` as Objective-C++ with ARC; `.c` as C; headers never compiled.
- [ ] Compile zones: `engine/`, `game/`, `tools/` production (no exceptions, no RTTI, no stack protector, warnings as errors); `tests/` with exceptions for Catch2 and warnings as errors; `third_party/` nothing but its build file. The option values are taken from `cmake/EngineCompilerOptions.cmake` into one table in the tool's code.
- [ ] Links from the graph: a target links the libraries of the modules it includes, transitively, plus the map's `syslib` libraries those modules own; the RHI backend rule (a program that links `rhi` links every backend the probes found).
- [ ] Flavors: every flavor the platform has by default; a `flavors` key in a build file narrows it.
- [ ] Test marker lines (Day 506's syntax) read from test sources into each test's properties; `test:` lines of `tests/phases.txt` for non-Catch2 tests.
- [ ] `tools/vsebuild/buildfile/`: `build.conf` read with `settings::ConfigDocument`; the keys of the spec; lists add, `sources` replaces, scalars replace; `[variant.<name>]` makes one more target from the same sources with its own defines; `[step.<name>]` declares a host step; an unknown key, a missing file or a bad value is an error with file, line and column; a `build.conf` outside `third_party/` without a leading comment is a warning.
- [ ] `vsebuild explain <file|target|directory>`: which target a file belongs to and why (the map line, the entry point found, the build file key), a target's sources, links with the include edge that caused each, flavors, zone options and properties.
- [ ] Fixture trees under `tests/vsebuild/fixtures/scan/` (a small module tree with a platform directory, two programs in one directory, a test directory with a crash child, a build file that adds, one that replaces, one with an error): `TargetSet` compared with expected text; listed in `.clang-format-ignore` if they hold planted violations.
- [ ] On the real tree: `vsebuild explain` for every CMake target name is reviewed against the CMake target's sources; differences either fixed in the scan or listed for Day 515's comparison file (expected: the foundation split into map modules).
- [ ] Platform by file name: a file whose name ends in `_linux`, `_posix`, `_windows` or `_macos` before its extension or before `_test` (`io_windows_test.cpp`, `wsa_error_map_windows_test.cpp`) is that platform's, like a platform directory; `lsan_options.cpp` and the other platform-only files the inventory lists outside such names (`os/gpu_driver_probe.cpp`, `debug/stack_trace_backtrace.cpp`, `rhi/vulkan/vk_xlib_surface.cpp`) are renamed or moved into a platform directory where that is right, and get `linux_sources`/`windows_sources`/`macos_sources` keys where it is not (inventory engine #84).
- [ ] `.m` files are Objective-C (ARC), `.mm` Objective-C++ (inventory engine #3).
- [ ] Death tests: a test executable whose sources include `debug/death_test.h` and call `RunInChild` gets `tests/debug/support/death_test_child.cpp` added by the scan (today `engine_enable_death_tests` adds it in four directories; inventory engine #121).
- [ ] Test executables: a test directory's own directory and `tests/support` are include directories by default; the other test include directories of today (`tests/io`, `tests/rhi`, `tests/renderer`, `tests/text`, `tests/ui`, `tests/ecs`, `tests/database`, ...) and the sources from outside the test directory (`tools/asset_mint/*.cpp`, `game/*` files, `tests/ecs/alloc_counter.cpp`, `tools/crash_extract`) are written in the directory's `build.conf` with `${source}` paths; several Catch2 executables in one directory (`tests/foundation`, `tests/net` with its `_sockets` executables, `tests/asset`) are `[variant]` sections; `tests/ecs/compile_fail/` is not part of `ecs_tests` (a `compile_fail` kind, Day 520) (inventory tests D1, D2, B2, B10, B17, B18).
- [ ] Windows subsystem: every program is linked as a console program, as CMake does; the `ENGINE_WINDOWED_PROGRAM` entry macro's own linker pragma picks the GUI subsystem (passing GUI for a Catch2 `main` breaks with LNK1561; inventory engine #49). The `windowed` key is not needed and is not added.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild explain` describes every target of the real tree, the fixture trees give their expected target sets, and build files add, replace and fail as the spec says.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
