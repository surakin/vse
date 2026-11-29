# Phase 29 / Day 507 — The Bootstrap Scripts and the Tool's Skeleton

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 506.

A fresh checkout gets a working `vsebuild` from one script and one compiler command, with no other build tool.

## Tasks

- [ ] `tools/vsebuild/main.cpp`: the entry point, commands parsed with `os::CommandLine` (`configure`, `build`, `test`, `clean`, `install`, `compdb`, `explain`, `compare-cmake`, `version`, `help`; the unwritten ones say "not yet available" and return a distinct exit code); `vsebuild version` prints the tool version and the compiler it was built with.
- [ ] `tools/vsebuild/bootstrap.cpp`: a unity file that `#include`s the tool's sources and exactly the foundation and `engine/jobs` sources the tool needs, named file by file (base, `os`, `mem`, `log`, `containers`, `string`, `io`, `sync`, `cstr`, `lang`, `settings/config_text.cpp`, `settings/key.cpp`, the jobs scheduler); no file of `foundation/debug` except `debug/compiler.h`; no generated step.
- [ ] `bootstrap.sh` (repo root; Linux, macOS, Git Bash): picks `clang++` if installed, else `g++` (the rule the CMake build uses on Linux), Apple clang on macOS; one command with the production options and warnings as errors, debug info, `-O1`; output `build/bootstrap/vsebuild`; prints the command it ran; fails with a clear message when no compiler is found.
- [ ] `bootstrap.ps1` (repo root; Windows): finds MSVC with vswhere and the registry the way `cmake/toolchains/windows-common.cmake` does (never a developer prompt; the MSVC and SDK include and library directories passed as flags, `/external:I` with `/external:W0` and `/LIBPATH:`, as the toolchain files do; the environment is never read for them), compiles `bootstrap.cpp` with `cl` and `/W4 /WX`; output `build\bootstrap\vsebuild.exe`. Written today, run on the PC on Day 533 (`KNOWN-ISSUES.md` lists it as unchecked).
- [ ] **A test that the bootstrap list is complete:** `bootstrap_sources_check` (tests/vsebuild, phase 29) computes the include closure of the tool's sources and fails, naming the file, when `bootstrap.cpp` misses a needed `.cpp` or names one that is not needed.
- [ ] **A test that the bootstrap works:** `bootstrap_smoke` runs `bootstrap.sh` into a temporary build directory and runs `vsebuild version` (labelled `soak` if it takes over 30 s).
- [ ] `tests/phases.txt` gains the `flavors 29` lines (`linux: plain,asan,tsan`, `windows: plain,asan`, `macos: plain,asan,tsan`) with the first phase-29 tests, and `tests/module_map.txt` the lines for `tools/vsebuild` and `tests/vsebuild` (phase 29) (moved from Day 506).
- [ ] During coexistence CMake also builds `tools/vsebuild` and `tests/vsebuild` (a Catch2 executable for the tool's unit tests, flavors plain, asan, tsan), so ctest runs them; `ARCHITECTURE.md` lists `vsebuild` in the tools layer.
- [ ] `docs/guide/build-tool.md` created: what the tool is, the bootstrap, the commands so far (reference facts; the tutorial waits for Day 538).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `./bootstrap.sh` on a fresh clone produces `build/bootstrap/vsebuild` and `vsebuild version` runs; the bootstrap list is checked by a test; CMake builds the tool and its tests too.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
