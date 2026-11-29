# Phase 29 / Day 506 — Design Details, the CMake Inventory, the Baseline and Phase Setup

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Phase 28 complete on Linux; the design `docs/superpowers/specs/2026-11-29-build-tool-design.md` (approved by the user 2026-11-29).

Start the phase: settle what the design left to this day, list everything the CMake build does so no later day forgets a piece, and record the numbers CMake reaches today.

## Tasks

- [ ] `scripts/test-phase.sh --start-day`; `CURRENT_PHASE` becomes 29 in this commit (it changes only in the commit that starts the phase); `tests/phases.txt` gains phase 29 in its header comment and a `flavors 29 plain,asan,tsan` line (Windows `plain,asan`); `tests/module_map.txt` gains `tools/vsebuild` and `tests/vsebuild` with phase 29 (and the phases of the gates the day files port); `STATUS.md` says the phase started.
- [ ] **The inventory** (an appendix of the spec, `## Appendix A: what CMake does today`): one row per thing the CMake build does, found by reading every `CMakeLists.txt` and `.cmake` file of ours and of `third_party/`: each option and cache variable, each `find_package`/`find_library`/`pkg_check_modules`, each imported target, each `add_custom_command`/`add_custom_target`, each generated file (`configure_file`, the shader embeds, `build_paths`-like defines), each target property used (`LINK_OPTIONS`, version scripts, `SKIP_UNITY_BUILD_INCLUSION`, `WIN32_EXECUTABLE`, RPATH and install names, `POSITION_INDEPENDENT_CODE`, ...), each test property (`LABELS`, `TIMEOUT`, `ENVIRONMENT`, `WILL_FAIL`, `SKIP_RETURN_CODE`, `RESOURCE_LOCK`, `RUN_SERIAL`, fixtures), each install rule, each of the 82 `.cmake` scripts with the test or gate that runs it. Each row names the day of this phase that replaces it; a row with no day is a planning gap fixed by editing the day files in this commit.
- [ ] **The build file** (spec, `## The build file in full`): every `build.conf` key with its meaning and an example (`sources`, `exclude`, `defines`, `include_dirs`, `system_libs`, `kind` = library/program/test/none, `name`, `flavors`, `options`, `[variant.<name>]` sections for same-sources-different-defines builds, `[step.<name>]` for a host step: `program`, `inputs`, `outputs`, `arguments`), how a key adds to or replaces the scan's result (lists add; `sources` replaces; a scalar replaces), and that an unknown key is an error naming the file and line. Built on `settings::ConfigDocument`, so `#` comments and `[sections]` follow `docs/guide/settings.md`'s format.
- [ ] **The test marker line** (spec): `// vsebuild: <key>[=<value>] ...` in a test source, keys `soak`, `display`, `crash`, `timeout=<seconds>`, `env=<NAME>=<value>`, `will_fail`, `skip_return_code=<n>`, `serial`, `lock=<name>`; per test case or per file (the rule written down: a marker on the line before `TEST_CASE` applies to that case; at the top of the file, to every case in it). Every existing property found by the inventory maps to one of them or to a `test:` line.
- [ ] **The state file** (spec): where it lives (`build/vse-<configuration>/.vsebuild/state`), what it records per output (a 128-bit hash of the command line and the tool version, the input list with sizes and modification times, the discovered headers), how it is written (append a journal, compact on exit, atomic replace through `io::WriteFileAtomic`), and that a damaged state file means a full rebuild with a warning, never a wrong build.
- [ ] **The comparison's normalization rules** (spec): paths made relative to the source and build roots, the build directory spelled as a token, response files expanded, the order of `-I` and `-D` kept (it matters) but duplicate flags folded only where the compiler treats them as one, object file names ignored, and how unity-on trees are compared (by the set of source files compiled and their flags, not by the merged files).
- [ ] **The baseline on Linux:** configure the `linux` preset fresh and record in the spec (the machine, the compiler versions, the CPU count): a clean build time, a no-change build time, a one-file change in a module (`engine/spatial/static_bvh.cpp`) and a foundation header touch (`engine/foundation/containers/vector.h`), each the median of three, with Ninja; the count of compile commands (unity on and off), link commands and ctest tests per flavor (`ctest -N` with `-L`). The PC and the Mac record their own on Days 532 and 533 before they switch.
- [ ] Day files 507-537 adjusted where the inventory or the details changed their scope (a missed feature gets a task in the day that owns its kind).
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (a planning day: no `/code-review`).

**Done:** The spec has the inventory with a day for every row, the build file, marker, state file and comparison rules written out, and the Linux baseline numbers; `CURRENT_PHASE` is 29 and the phase label is in `tests/phases.txt`.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
