# Phase 29 / Day 507 — The Bootstrap Scripts and the Tool's Skeleton

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 506.

A fresh checkout gets a working `vsebuild` from one script and one compiler command, with no other build tool.

## Tasks

- [x] `tools/vsebuild/main.cpp`: the entry point, commands parsed with `os::CommandLine` (`configure`, `build`, `test`, `clean`, `install`, `compdb`, `explain`, `compare-cmake`, `version`, `help`; the unwritten ones say "not yet available" and return a distinct exit code); `vsebuild version` prints the tool version and the compiler it was built with.
- [x] `tools/vsebuild/bootstrap.cpp`: a unity file that `#include`s the tool's sources and exactly the foundation and `engine/jobs` sources the tool needs, named file by file (base, `os`, `mem`, `log`, `containers`, `string`, `io`, `sync`, `cstr`, `lang`, `settings/config_text.cpp`, `settings/key.cpp`, the jobs scheduler); no file of `foundation/debug` except `debug/compiler.h`; no generated step.
- [x] `bootstrap.sh` (repo root; Linux, macOS, Git Bash): picks `clang++` if installed, else `g++` (the rule the CMake build uses on Linux), Apple clang on macOS; one command with the production options and warnings as errors, debug info, `-O1`; output `build/bootstrap/vsebuild`; prints the command it ran; fails with a clear message when no compiler is found.
- [x] `bootstrap.ps1` (repo root; Windows): finds MSVC with vswhere and the registry the way `cmake/toolchains/windows-common.cmake` does (never a developer prompt; the MSVC and SDK include and library directories passed as flags, `/external:I` with `/external:W0` and `/LIBPATH:`, as the toolchain files do; the environment is never read for them), compiles `bootstrap.cpp` with `cl` and `/W4 /WX`; output `build\bootstrap\vsebuild.exe`. Written today, run on the PC on Day 533 (`KNOWN-ISSUES.md` lists it as unchecked).
- [x] **A test that the bootstrap list is complete:** `bootstrap_sources_check` (tests/vsebuild, phase 29) computes the include closure of the tool's sources and fails, naming the file, when `bootstrap.cpp` misses a needed `.cpp` or names one that is not needed.
- [x] **A test that the bootstrap works:** `bootstrap_smoke` runs `bootstrap.sh` into a temporary build directory and runs `vsebuild version` (labelled `soak` if it takes over 30 s).
- [x] `tests/phases.txt` gains the `flavors 29` lines (`linux: plain,asan,tsan`, `windows: plain,asan`, `macos: plain,asan,tsan`) with the first phase-29 tests, and `tests/module_map.txt` the lines for `tools/vsebuild` and `tests/vsebuild` (phase 29) (moved from Day 506).
- [x] During coexistence CMake also builds `tools/vsebuild` and `tests/vsebuild` (a Catch2 executable for the tool's unit tests, flavors plain, asan, tsan), so ctest runs them; `ARCHITECTURE.md` lists `vsebuild` in the tools layer.
- [x] `docs/guide/build-tool.md` created: what the tool is, the bootstrap, the commands so far (reference facts; the tutorial waits for Day 538).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `./bootstrap.sh` on a fresh clone produces `build/bootstrap/vsebuild` and `vsebuild version` runs; the bootstrap list is checked by a test; CMake builds the tool and its tests too.

## Notes

- **The bootstrap list follows what the tool uses, not a fixed module list.** The task named the foundation modules and the job scheduler up front; `tests/vsebuild/bootstrap_sources.sh` computes the list the way a static linker pulls objects from archives (strong definitions from the tool's own objects outward), so today it is six files (`log/log.cpp`, `log/output.cpp`, `log/tty_log_device.cpp`, `os/terminal.cpp`, and `os/linux/os.cpp` with `os/posix/os_posix.cpp`): the command line and the heap allocator are header-only templates. The list grows as the tool does, and `bootstrap_sources_check` keeps it exact. Shown failing both ways (a needed file removed, an unneeded one added) before committing.
- **Per-platform engine sources sit in the tool's own platform files** (`tools/vsebuild/<platform>/bootstrap_<platform>.cpp`): `module_deps_check` refuses a per-platform include from a neutral file, so the map names `tools/vsebuild/linux/`, `macos/` and `windows/` as owners of `os/linux/`, `os/macos/`, `os/windows/` and `os/posix/`, as `tools/crash_extract/windows/` is for `os/windows/`. The macOS and Windows files are written by analogy and unverified (`KNOWN-ISSUES.md`).
- **`build_defs.h` gained `ENGINE_COMPILER_NAME` and `ENGINE_COMPILER_VERSION_TEXT`** (string literals) for `vsebuild version`: the rule says compiler questions go through that header (`docs/guide/foundation-types.md` updated).
- **`bootstrap.sh` and `bootstrap.ps1` got lines in `tests/module_map.txt`** (phase 29): `--affected` refused the unmapped paths, as it should.
- **Exit codes:** 64 (usage) and 69 (not available), the sysexits values `tools/crash_extract` already uses.
- **Runs:** `scripts/test-phase.sh --affected` (plain; a foundation header changed, so every phase): `ran 4657 of 12506 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 96 s`, all passed, after two fixes found by the earlier runs (the new spec pages linked from `docs/README.md`, `docs_links`; the expected phases of `test_phase_script_affected_foundation_source` gained 29 with the new map lines). `ctest -L docs` 13 of 13. Clang and GCC, unity on and off: the new targets build clean; the bootstrap also builds with GCC. Not run: asan and tsan (no concurrency, lifetime or memory code), the PC, the Mac.
- The bootstrap takes about 1 s; `vsebuild version` prints `vsebuild 0.1.0` and `compiler: clang (Clang 23.1.5)` (GCC: `compiler: gcc (16.2.1 20260810)`).
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's uncommitted diff: 10 findings (4 important, 6 nits), all verified and fixed.

1. **Important, fixed:** `bootstrap_sources.sh` only appended to its symbol tables and kept old objects, and the ctest passes a fixed work directory, so a second run mixed in the first run's data. Now it clears `obj/` and the tables at the start and deletes each object before compiling it. Regression shown: a stale reference planted in the work directory no longer pulls `mem/arena_allocator.cpp` into the list (0 matches). No ctest for it: it would have to edit the tool's sources.
2. **Important, fixed:** `bootstrap.ps1` linked no import libraries, but `os/windows/os.cpp` calls `BCryptGenRandom`: now `bcrypt.lib`, `user32.lib` and `wtsapi32.lib`, as `foundation_base` links. Unverified until the PC (Day 533).
3. **Important, fixed:** `/Fo<dir>\` ended in a backslash, which Windows PowerShell 5.1 does not escape when it quotes an argument with a space: now `/Fo<dir>\vsebuild.obj`.
4. **Important, fixed:** `bootstrap.sh` and the guide claimed Git Bash works, but that build needs MSVC's defines, libraries and manifest: the script now refuses on MINGW, MSYS and Cygwin and names `bootstrap.ps1`, and the claim is gone from the script header and the guide.
5. **Nit, fixed:** `Fail` used `Write-Error`, which under `ErrorActionPreference = Stop` ends the script with exit 1: now one line on stderr and `exit 2`.
6. **Nit, fixed:** the Developer Command Prompt check compared raw strings and failed even when an override chose the other toolset: it now normalizes slashes, warns when an override was given (as `windows-common.cmake` does), and the script clears `INCLUDE` and `LIB` for the compile.
7. **Nit, fixed:** a change to a foundation `.cpp` that the bootstrap compiles did not select the bootstrap tests in `--affected`: phase 29 added to the `engine/foundation`, `io`, `settings`, `os/windows`, `os/macos` and `os/posix` lines of `tests/module_map.txt`.
8. **Nit, fixed:** a relative `--work` was created before the script changed to the repository root: the work directory is made absolute first (checked with `--work rel-tmp`).
9. **Nit, fixed:** sources not yet staged were not in the candidate or tool lists: `git ls-files --cached --others --exclude-standard`.
10. **Nit, fixed:** `--cxx` or `--out` as the last argument hit bash's unbound-variable error; a `$CXX` with a launcher was refused. Both now handled (exit 64 with the usage line; `CXX="env clang++"` builds).

