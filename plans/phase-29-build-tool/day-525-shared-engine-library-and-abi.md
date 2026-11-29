# Phase 29 / Day 525 — The Shared Engine Library, the ABI Check and the Library Tests

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 524.

`--shared`: one shared library with hidden symbols and one export, as `-DENGINE_BUILD_SHARED=ON` builds it.

## Tasks

- [ ] `--shared`: every module compiled with PIC and hidden visibility, linked into one `engine` shared library with the version script (`engine_get_api` only) on Linux, the export list and `@rpath` install name on macOS, the `.def`/import library and PDB on Windows, the `SONAME` and the symbol versioning of today; the static libraries unchanged for the default build.
- [ ] `tests/engine_library/build.conf`: its 37 executables as programs and `[variant]` sections (the consumer programs, the loaders, the hosts, the C samples, the `noimport` and test-extension variants), each named as today.
- [ ] The ABI snapshot check (`abi/engine_api.snapshot`, `tools/abi_check`) runs against the `vsebuild` library; the exported symbol list is identical to the CMake build's (compared with `nm -D`, recorded).
- [ ] The engine library tests listed equal to ctest's and passing under both, in every flavor that has them; the asan runtime sharing and tsan as the CMake build sets them.
- [ ] The comparison for `--shared` (both compilers) clean.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild configure linux --shared` builds the shared engine with the same exports as CMake, and the engine library tests pass under both.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
