# Phase 29 / Day 516 — Build Files for the Simple Vendored Libraries

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 515.

Ten of the thirteen vendored libraries have plain source lists and a few defines: give each its `build.conf`.

## Tasks

- [ ] `build.conf` for `third_party/catch2` (including `Catch2WithMain`), `zlib`, `libpng` (its committed `pnglibconf.h`), `libogg`, `libvorbis` (decode-only file set), `yyjson`, `sqlite` (the defines of today), `stb_image` (the JPEG decoder translation unit), `nlohmann_json` (header-only: include directory only, for `tools/shader_mint` and its tests), `freetype` (the module list, `ftoption.h` choices, zlib and libpng **off** as today; the future 3D text project turns them on): each written from the library's current CMake, with a leading comment naming the CMake file it replaces.
- [ ] A header that a library's CMake generates at configure time (`configure_file`) becomes a committed file under the library (with a note in its `VENDORED.md` saying which options it encodes) or a `[step]` when it depends on the configuration; none needs CMake.
- [ ] Each library keeps its own flags: no engine warnings, no `-Werror` (the CMake build adds `ENGINE_WARNING_COMPILE_OPTIONS` after `third_party/` for this reason); the comparison lists any flag CMake's own defaults added that the build file does not (expected: none after fixing).
- [ ] The comparison clean for all ten (unity off; the vendored libraries are not unity-built today unless the inventory says otherwise); the tests that use only these libraries and the foundation layers (`tests/cstr`, `tests/lang`, `tests/sync`, `tests/types`, `tests/settings`, `tests/io` where no `debug` link is needed) link under `vsebuild` and pass when run directly (the runner comes on Day 519).
- [ ] Each library's `VENDORED.md` names its `build.conf` and how to update it with the library.
- [ ] Flavors as today: zlib, libpng, libogg, libvorbis, the stb JPEG decoder and yyjson are built plain, asan and tsan; the others plain only (a `flavors` key in each); Catch2's library names as the tests link them (inventory tools A, engine #60).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Ten vendored libraries build from their `build.conf` with commands equal to CMake's, and the first test executables link and pass under `vsebuild`.

## Notes

- **From Day 515:** the foundation's test directories have their build files (`tests/foundation`, `tests/types` with
  `types_tests_portable`, `tests/io`, `tests/settings`, `tests/support`) and their compile commands equal CMake's apart from
  Catch2's include directories; they compile and link here, with Catch2's build file. The CMake tests link
  `Threads::Threads` (`-lpthread`): decide it with Catch2's links (`tools/vsebuild/cmake_differences.txt` lists it). The
  Catch2 entries of that file go stale today and are removed.

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
