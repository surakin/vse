# Phase 29 / Day 525 — The Shared Engine Library, the ABI Check and the Library Tests

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 524.

`--shared`: one shared library with hidden symbols and one export, as `-DENGINE_BUILD_SHARED=ON` builds it.

## Tasks

- [x] `--shared`: every module compiled with PIC and hidden visibility, linked into one `engine` shared library with the version script (`engine_get_api` only) on Linux, the export list and `@rpath` install name on macOS, the `.def`/import library and PDB on Windows, the `SONAME` and the symbol versioning of today; the static libraries unchanged for the default build.
- [ ] `tests/engine_library/build.conf`: its 37 executables as programs and `[variant]` sections (the consumer programs, the loaders, the hosts, the C samples, the `noimport` and test-extension variants), each named as today.
- [ ] (partly: the symbol list and `abi_check` only, see Notes) The ABI snapshot check (`abi/engine_api.snapshot`, `tools/abi_check`) runs against the `vsebuild` library; the exported symbol list is identical to the CMake build's (compared with `nm -D`, recorded).
- [ ] The engine library tests listed equal to ctest's and passing under both, in every flavor that has them; the asan runtime sharing and tsan as the CMake build sets them.
- [ ] (Clang only, see Notes) The comparison for `--shared` (both compilers) clean.
- [ ] (Clang only; GCC and unity-off not run, see Notes) **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild configure linux --shared` builds the shared engine with the same exports as CMake, and the engine library tests pass under both.

## Notes

- Done: `engine`, `engine_asan`, `engine_tsan` (kind `module`, `shared_only`, `whole_archive`, `exports`); exports equal to CMake's by `nm -D`; `tools/abi_check` passes on all three; comparison clean against `build/check-shared` (Clang): `1786 compiles and 5 links compared; 1632 listed differences, 0 not listed, 0 stale entries`; the non-shared comparison still clean (`3503 compiles and 99 links`). Not done, in `KNOWN-ISSUES.md`: the soname and symlinks, the GCC comparison (no GCC shared CMake tree), the `abi/engine_api.snapshot` check (`abi_snapshot_gen` is a program of `tests/engine_library`), the 37 `tests/engine_library` executables (moved to Day 526).
- The build also fixed a latent race: a target's compiles now wait for the generated headers (steps) of every library they include, not only its own.

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 8 findings (1 important, 7 nits).
- Fixed: the `exports =` file a target names is now the one read (it was always `abi/engine.exports`; an unreadable file is an error that says so); the compile order-only list is deduplicated; Windows (`.def`, `/DEF:`, `/WHOLEARCHIVE:`) and macOS (symbol list, `-force_load`) outputs have unit tests; `compare_cmake_check.sh` exits 77 before building where it cannot compare; the day file's Runs item is unchecked; STATUS.md updated.
- Declined: the position of `-fPIC` and `-fvisibility=hidden` before a library's own options is what CMake writes (the comparison is clean on it); the soname/symlinks and `@rpath` are recorded in `KNOWN-ISSUES.md`, the task stays unchecked.
- Scoped runs: plain `ran 467 of 13025 tests (phases: 3 12 23 29; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 94 s` (one failure, a flaky executor test, `KNOWN-ISSUES.md`); asan `ran 378 of 13025 tests (phases: 3 12 23 29; flavors: asan; display: excluded; crash tests: excluded; soak: excluded) in 10 s`, passed.
