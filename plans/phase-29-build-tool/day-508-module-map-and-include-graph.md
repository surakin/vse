# Phase 29 / Day 508 — The Module Map and Include Graph Library; the Dependency Gate in C++

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 507.

The build and the dependency gate read one map and one graph: write that library once, in C++, and move `module_deps_check` onto it.

## Tasks

- [x] `tools/vsebuild/graph/` (a library of the tool, also linked by the gate): `ModuleMap` (parses `tools/module_deps_check/modules.txt`: `scan`, `exclude`, `include-dir`, `system-include`, `module`, `allow`, `same-layer-ok`, `forbid`, `platform-dir`, `layer`, `target`, `syslib`, `platform-header`; errors with file and line), `IncludeScanner` (quoted and angle includes of a file, read the way `check.cmake` does today; its rules written down in the guide), `IncludeGraph` (resolved edges, the longest-path module rule, the include directories in order), `LayerCheck` (upward edges, cycles, `forbid`, platform-dir and platform-header rules, the allow list with a stale-entry failure).
- [x] `tools/module_deps_check/main.cpp`: the gate as a C++ program over the library, same arguments, same messages and exit codes as `check.cmake`; the ctest `module_deps_check` and its fixture tests switch to it.
- [x] **Equivalence:** run the CMake script and the C++ program on the real tree and on every planted fixture; the reports must be identical (sorted); the comparison is recorded in this file; then `tools/module_deps_check/check.cmake` is deleted.
- [x] Speed: the C++ gate's time on the tree recorded beside the script's.
- [x] Unit tests (tests/vsebuild): map parsing errors, include scanning (comments, strings containing `#include`, line continuations, `#if 0`: what counts and what does not), longest-path resolution, a cycle and an upward edge reported with the path that makes them.
- [x] **Refinement from the inventory (Day 506):** where a CMake library is a part of one map module today (the map's `target` lines: `platform_input` (headers only) inside `platform`, `renderer_reflection` and `renderer_passes` inside `renderer`, `rhi_vulkan` and `rhi_backends` inside `rhi`, `ui_window` inside `ui`, `database_sqlite` inside `database`, and any other the `target` lines show), the map gains a module of its own with its layer, so "one library per module" keeps the split. The `renderer_reflection` split is what keeps `tools/shader_mint` out of a cycle with the renderer's generated shader includes (inventory engine #85, #88); `ARCHITECTURE.md` updated in the same commit.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `module_deps_check` is a C++ program on the shared graph library, its output identical to the old script's on the tree and the fixtures, and `check.cmake` is gone.

## Notes

- **Regex lines became wildcards** (the user, 2026-11-29: "Write down the regex future foundation module and continue"): the engine has no regex and `std::regex` is not allowed, so the map's `system-include` and `platform-header` lines are `io::MatchesWildcard` patterns now, one alternative per line; the foundation regex module is written down as a future project (`plans/future/foundation-regex.md`, linked from `PLAN.md`), and Day 527 decides whether the gate ports need it. The one `system-include` line matched nothing and was removed (with a comment saying why).
- **The scanner reads includes the way `check.cmake` did**, not as the task first said: a line starting with `#include`/`#import` counts, including inside `#if 0` and platform `#if` blocks (the edge exists on some platform); a commented-out include and a string do not. The task's wording was corrected.
- **Link lines too:** the script also judged CMake `target_link_libraries` lines, `add_library`/`add_executable` targets and `syslib` links; the C++ gate keeps that until CMake is deleted.
- **Equivalence** (the script with the regex maps, the program with the wildcard maps; sorted reports): identical on the tree (689 module edges, 0 problems, before the new modules) and on all 14 fixture cases (`clean`, `upward`, `upward_objc`, `cycle`, `platform`, `link`, `syslib`, `platform_header`, `unresolved`, `unmapped`, `stale`, `no_reason`, `allowed`, `no_layer`). The first comparison found one bug in the port (an allow-list entry's length check off by one), fixed before the script was deleted.
- **Speed:** the C++ gate 0.17 s on the tree, the script 1.97 s.
- **The map gained:** `include-dir tools/vsebuild`; modules `platform_input` (`input.h`, `input_event.h`), `renderer_reflection`, `renderer_passes`, `database_sqlite` (the inventory's refinement; 0 problems: every include between the parts goes the way CMake links them); `tools/vsebuild_graph` and `tools/vsebuild_common` (mapping `graph/` alone exposed a cycle through `common.h`). Now 738 module edges, 0 problems.
- **The bootstrap now compiles every tool source** (`graph/` included) and 17 engine sources (the file layer joined); the check also fails when `bootstrap.cpp` leaves out a tool source (shown failing with `graph/include_scan.cpp` removed). On macOS the platform file is `bootstrap_macos.mm` (the file layer has an Objective-C++ source), a second input of the same compile command, with ARC and the foundation's frameworks; unverified until Day 534.
- **Runs:** `scripts/test-phase.sh --affected`: `ran 4667 of 12536 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 95 s`, all passed (an earlier run caught `std_usage_check` reading a local named `floor(` as the C function: renamed). `vsebuild_tests` plain, asan and tsan: 15 cases each, passed. `ctest -L docs` 13 of 13. Clang and GCC, unity on and off, the bootstrap with both compilers: clean.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 7 findings (1 important, 6 nits), all verified and fixed.

1. **Important, fixed:** the gate folded `..` as text before asking the file system, so `#include "ghost/../mid/b.h"` resolved (to `engine/mid/b.h`) although `ghost` does not exist and the compiler cannot open it; the old script reported it unresolved. The file system is now asked about the path as written, and the folded form only names the module. Regression: a line added to the `unresolved` fixture and the test `Dependency check: an include through a missing directory does not resolve, as for the compiler`, shown failing before the fix.
2. **Nit, fixed:** a missing `--root` or an unreadable subdirectory passed with exit 0 (nothing checked). Now exit 2 with the reason (test: `a root that does not exist cannot be checked`; an unreadable directory checked by hand: `permission_denied`, exit 2). A scan directory the tree lacks still holds nothing (fixture trees lack `game/`). The `allowed` fixture test now expects the exact count (3 edges), not any number.
3. **Nit, fixed:** `plans/future/foundation-regex.md` was untracked: added in this commit.
4. **Nit, fixed:** `ARCHITECTURE.md` and the allow list still named `check.cmake`, and the measured edge count was stale (616): updated (738).
5. **Nit, fixed:** clang-format had reflowed the directive table in `graph/module_map.h` into prose: rewritten as list items.
6. **Nit, fixed:** `wayland-*.h` was wider than the regex it replaced (`*` crosses `/`); the line matched nothing on the tree, so it was removed with a comment.
7. **Nit, fixed:** on macOS the bootstrap check ignored `.mm` engine sources: they are candidates there (compiled with ARC), and the include parser takes `.cpp` and `.mm` (with `sed -E`, which BSD `sed` also has).

