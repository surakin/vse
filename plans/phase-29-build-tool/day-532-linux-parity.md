# Phase 29 / Day 532 — Linux Parity: Both Build Systems, Every Flavor

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 531.

Before the other machines: prove on Linux that `vsebuild` does everything CMake does, in full.

## Tasks

- [ ] `vsebuild compare-cmake` clean (apart from listed differences) for `linux` and `linux-nojit`, Clang and GCC, unity off, static and `--shared`; with unity on, both builds compile clean.
- [ ] `vsebuild test --all --flavor all` and `scripts/test-phase.sh --all --flavor all` (CMake): the test lists equal per flavor (names and labels), and the results the same (failures and flakes only the ones already in `KNOWN-ISSUES.md`); both final lines recorded.
- [ ] `vsebuild test -L docs` and `ctest -L docs` the same; the demos the phase ships (none new) and the existing demos start under `vsebuild`.
- [ ] A fresh clone: `./bootstrap.sh && build/bootstrap/vsebuild configure linux && build/bootstrap/vsebuild build && build/bootstrap/vsebuild test` succeeds with nothing but the prerequisites of `BUILD.md` minus CMake and Ninja (checked in a container or a clean user account, recorded).
- [ ] Every difference found is fixed in this day or filed in `KNOWN-ISSUES.md` with the day that fixes it (no later than Day 535).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** On Linux both build systems build and test the same things with the same results in every flavor, and a fresh clone builds and tests with `vsebuild` alone.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
