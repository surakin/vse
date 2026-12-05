# Phase 29 / Day 531 — Install, the Host Package, VS Code Files and clang-tidy

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 530.

What a host and an editor consume: the installed library, the files that describe it, and the editor's build and launch entries.

## Tasks

- [x] `vsebuild install <prefix>`: the public headers (`include/engine/engine_c.h` and what the CMake install rules install today), the static or shared library, on Windows the import library and PDB, on macOS the install name; a manifest of installed files; nothing outside the prefix.
- [x] `<prefix>/lib/pkgconfig/engine.pc` (`Cflags`, `Libs`, `Libs.private` for the static build's system libraries) and `<prefix>/lib/cmake/Engine/EngineConfig.cmake` and `EngineConfigVersion.cmake` as plain text written by the tool (the imported target `engine::engine` with the properties today's `EngineConfig.cmake.in` gives), so a host that uses CMake keeps `find_package(Engine)` working: the names stay, like `libengine` and `engine_c` (inventory engine #113, #114).
- [x] `install_consumer` (from Day 529): builds a small C host against the installed package through `engine.pc` and the compiler, and runs it; a second form consumes it through CMake and runs only where `cmake` is installed (skipped with a reason otherwise; labelled so a scoped run can leave it out).
- [x] VS Code: `vsebuild compdb --link-root` for clangd and the C/C++ extension; `vsebuild vscode` writes `.vscode/tasks.json` entries (build, test current phase, test affected) and `launch.json` entries for every program (the debugger per platform: `cppdbg` with gdb or lldb, `cppvsdbg` on Windows), merging with a person's own entries (generated entries carry a marker; others are kept); `.vscode/` stays ignored by git.
- [x] `scripts/tidy.sh` reads the tool's non-unity `compile_commands.json` (`vsebuild compdb --unity=off`).
- [x] The IDE project generators (Visual Studio, Xcode) recorded as a later item in the phase file (the user: "we will need IDE project generators at the end").
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** A host builds against the installed package through `engine.pc` (and through `find_package` where CMake exists), VS Code builds, tests and launches from generated entries, and clang-tidy runs on the tool's database.

## Progress (2026-12-05)

- `vsebuild install <prefix>` (`tools/vsebuild/install/`): from a `--shared` tree, `include/engine/*.h`, the library under its versioned name (the link sets the soname, macOS the install name), `lib/pkgconfig/engine.pc`, `lib/cmake/Engine/EngineConfig.cmake` and `EngineConfigVersion.cmake` as plain text, and `share/engine/manifest.txt`; nothing outside the prefix. No development symbolic link (the file layer makes none): the package files name the versioned file. A static tree is refused.
- `tools/install_consumer` replaces `install_consumer.cmake`: installs with the command it is given (`vsebuild install`, or `cmake --install` under CMake), checks the installed headers and the manifest, then builds `tests/engine_library/consumer` through `engine.pc` and the compiler (`engine_install_pkgconfig`) or through `find_package(Engine)` (`engine_install_consumer`; skipped without cmake). `vsebuild test` arguments gained `${tree}`.
- `vsebuild vscode` (`tools/vsebuild/editor/`): tasks (build, test the current phase, test what changed) and a launch entry for each of the tree's 146 programs, between two marker comment lines, the person's own entries kept.
- `scripts/tidy.sh` reads the tool's non-unity database; `configure` and `compdb` write the paths header the commands name.
- IDE project generators: already a later item in the phase file ("Later items").

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high`: six findings. Fixed (each with a test, the stale-file one shown to fail without the fix): `install` removes what an earlier install wrote and this one does not (its manifest says which; files of the person's stay); `engine.pc` writes a space in the prefix as `\ `; `vsebuild vscode` adds the array to a file that is an object without it (`{ "version": ... }`); `compdb` says when the tree cannot be planned and the paths header is not written; STATUS.md and KNOWN-ISSUES.md. Declined, recorded in KNOWN-ISSUES.md: the library carries its soname `libengine.so.<major>` but the build tree holds only `libengine.so`, so a program of the tree that links it (none does under `vsebuild` yet: the shared-library tests are not ported) would not find it; the day that ports those hosts gives them a copy of the file under its soname or a run path. The trailing comma of the last generated entry is valid where VS Code reads the files (JSON with comments).

Run: `ran 548 of 13064 tests (phases: 3 6 12 23 29; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 105 s`, 548 passed; after the review fixes the vsebuild, install, vscode, compare-cmake (also on a CMake shared tree: 0 not listed, 0 stale), bootstrap, self-host, module and docs guards passed again (240 of 240; `ctest -L docs` 13 of 13); the two install tests pass under `vsebuild test` on a `--shared` tree. Clang (unity on and off) and GCC (both) build clean; `scripts/tidy.sh` on the day's files reads the tool's database and finds nothing.
