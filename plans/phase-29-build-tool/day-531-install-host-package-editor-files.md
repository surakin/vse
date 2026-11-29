# Phase 29 / Day 531 — Install, the Host Package, VS Code Files and clang-tidy

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 530.

What a host and an editor consume: the installed library, the files that describe it, and the editor's build and launch entries.

## Tasks

- [ ] `vsebuild install <prefix>`: the public headers (`include/engine/engine_c.h` and what the CMake install rules install today), the static or shared library, on Windows the import library and PDB, on macOS the install name; a manifest of installed files; nothing outside the prefix.
- [ ] `<prefix>/lib/pkgconfig/engine.pc` (`Cflags`, `Libs`, `Libs.private` for the static build's system libraries) and `<prefix>/lib/cmake/Engine/EngineConfig.cmake` and `EngineConfigVersion.cmake` as plain text written by the tool (the imported target `engine::engine` with the properties today's `EngineConfig.cmake.in` gives), so a host that uses CMake keeps `find_package(Engine)` working: the names stay, like `libengine` and `engine_c` (inventory engine #113, #114).
- [ ] `install_consumer` (from Day 529): builds a small C host against the installed package through `engine.pc` and the compiler, and runs it; a second form consumes it through CMake and runs only where `cmake` is installed (skipped with a reason otherwise; labelled so a scoped run can leave it out).
- [ ] VS Code: `vsebuild compdb --link-root` for clangd and the C/C++ extension; `vsebuild vscode` writes `.vscode/tasks.json` entries (build, test current phase, test affected) and `launch.json` entries for every program (the debugger per platform: `cppdbg` with gdb or lldb, `cppvsdbg` on Windows), merging with a person's own entries (generated entries carry a marker; others are kept); `.vscode/` stays ignored by git.
- [ ] `scripts/tidy.sh` reads the tool's non-unity `compile_commands.json` (`vsebuild compdb --unity=off`).
- [ ] The IDE project generators (Visual Studio, Xcode) recorded as a later item in the phase file (the user: "we will need IDE project generators at the end").
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** A host builds against the installed package through `engine.pc` (and through `find_package` where CMake exists), VS Code builds, tests and launches from generated entries, and clang-tidy runs on the tool's database.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
