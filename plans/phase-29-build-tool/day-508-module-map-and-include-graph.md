# Phase 29 / Day 508 — The Module Map and Include Graph Library; the Dependency Gate in C++

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 507.

The build and the dependency gate read one map and one graph: write that library once, in C++, and move `module_deps_check` onto it.

## Tasks

- [ ] `tools/vsebuild/graph/` (a library of the tool, also linked by the gate): `ModuleMap` (parses `tools/module_deps_check/modules.txt`: `scan`, `exclude`, `include-dir`, `system-include`, `module`, `allow`, `same-layer-ok`, `forbid`, `platform-dir`, `layer`, `target`, `syslib`, `platform-header`; errors with file and line), `IncludeScanner` (quoted and angle includes of a file, skipping comments and `#if 0` blocks the way `check.cmake` does today; its rules written down in the guide), `IncludeGraph` (resolved edges, the longest-path module rule, the include directories in order), `LayerCheck` (upward edges, cycles, `forbid`, platform-dir and platform-header rules, the allow list with a stale-entry failure).
- [ ] `tools/module_deps_check/main.cpp`: the gate as a C++ program over the library, same arguments, same messages and exit codes as `check.cmake`; the ctest `module_deps_check` and its fixture tests switch to it.
- [ ] **Equivalence:** run the CMake script and the C++ program on the real tree and on every planted fixture; the reports must be identical (sorted); the comparison is recorded in this file; then `tools/module_deps_check/check.cmake` is deleted.
- [ ] Speed: the C++ gate's time on the tree recorded beside the script's.
- [ ] Unit tests (tests/vsebuild): map parsing errors, include scanning (comments, strings containing `#include`, line continuations, `#if 0`), longest-path resolution, a cycle and an upward edge reported with the path that makes them.
- [ ] **Refinement from the inventory (Day 506):** where a CMake library is a part of one map module today (the map's `target` lines: `platform_input` (headers only) inside `platform`, `renderer_reflection` and `renderer_passes` inside `renderer`, `rhi_vulkan` and `rhi_backends` inside `rhi`, `ui_window` inside `ui`, `database_sqlite` inside `database`, and any other the `target` lines show), the map gains a module of its own with its layer, so "one library per module" keeps the split. The `renderer_reflection` split is what keeps `tools/shader_mint` out of a cycle with the renderer's generated shader includes (inventory engine #85, #88); `ARCHITECTURE.md` updated in the same commit.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `module_deps_check` is a C++ program on the shared graph library, its output identical to the old script's on the tree and the fixtures, and `check.cmake` is gone.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
