# Phase 29 / Day 510 — `os::Process` and the Compilers' Dependency Output

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 509.

The executor needs to start compilers and read what headers they used; the foundation has no general child-process API yet (the death tests start their own), so it gets one first (CLAUDE.md: add the wrapper before using it).

## Tasks

- [x] `os::Process` in `engine/foundation/os/process.h` (public: in `docs/reference/modules.txt` with the `os` module; mapped to `os_services` because it uses the containers): `Spawn(ProcessOptions) -> Result<Process>` with the program, the arguments (no shell), the environment (inherit plus overrides, or replace), the working directory, stdout and stderr to a pipe, to the console or to a file, and stdin closed; `Wait`, `TryWait`, `Kill`, the exit code or the terminating signal; `///` docs with `Fails:` labels.
- [x] Backends: `os/posix/process.cpp` (`posix_spawn` with file actions, `waitpid`), `os/windows/process.cpp` (`CreateProcessW` with a quoted command line built by the Windows quoting rules, inheritable pipe handles only for the child, a job object so a killed build kills its children), written today and run on Day 533; macOS shares the posix backend. `engine/foundation/os/BACKEND.md` (or the debug one, if that is where the list lives) gains the entry, and its list test stays green.
- [x] The death-test helper and the crash tests keep their own spawning (they run inside crash rules); `cmdline_access_check` allow list entry for the code that builds a child's `argv`, with its reason.
- [x] `tools/vsebuild/deps/`: the Make-syntax depfile parser (`-MD -MF`: escaped spaces, `$$`, line continuations, several targets, phony targets) and the `/showIncludes` reader (the `Note: including file:` prefix, which is localized: detected from a probe compile of a file that includes a known header, as Ninja does).
- [x] Tests: spawning (`true`/`false` equivalents built as test helpers, a child that writes a lot to both pipes without deadlocking, a child that is killed, environment override, working directory), the Windows quoting rules (table of argument to command line), depfile edge cases, `/showIncludes` with a German and an English prefix from fixtures.
- [x] `os::Process` used by nothing else in the engine yet; the shared-library build (`-DENGINE_BUILD_SHARED=ON`) still links (it is foundation code).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `os::Process` starts, reads, waits for and kills children on Linux, documented and tested in all three flavors; both dependency formats parse their fixtures.

## Notes

- **Built:** `os::Process` (`engine/foundation/os/process.h`, in the map's `os_services` module beside the command line because it uses the containers): `Spawn` with the program (or a `PATH` search), arguments (no shell), environment (added to or replacing the parent's), working directory, each output stream to the console, a pipe, nothing, a file, or standard error joined to standard output, standard input always empty; `CollectOutput` drains both pipes together; `Wait`, `TryWait`, `Kill` (the whole process group; a job object on Windows); a destroyed owner kills and reaps a running child. Errors are values (`SpawnError`, with the system's code). The neutral part (`os/process.cpp`) holds the names, the shared rule for relative programs and `AppendWindowsArgument`, the Windows quoting tested on every platform. Backends: `os/posix/process.cpp` (Linux and macOS: `posix_spawn`, its own process group, close-on-exec pipes, `POSIX_SPAWN_CLOEXEC_DEFAULT` on macOS) and `os/windows/process.cpp` (written, not compiled: `KNOWN-ISSUES.md`).
- **The dependency readers:** `tools/vsebuild/deps/depfile.*` (`ParseDepfile`, `DetectShowIncludesPrefix`, `ParseShowIncludes`).
- **Tests:** `tests/vsebuild/process_test.cpp` with the helper program `tests/vsebuild/process_child.cpp` (one mode per run), `tests/vsebuild/deps_test.cpp`: 41 cases in `vsebuild_tests` plain, asan and tsan. They live beside the build tool, the wrapper's first user, rather than in `tests/io`.
- **No `os` backend checklist exists** (the debugging facilities and the file layer have one); the wrapper's platform notes are in `process.h` and `docs/guide/platform-os.md`. `cmdline_access_check` needed no entry: the code that builds a child's `argv` does not index an `argv`.
- **The shared-library build** (`-DENGINE_BUILD_SHARED=ON`, `build/check-shared`) builds and links with the new foundation code.
- **Runs:** `scripts/test-phase.sh --affected` (a foundation header was added, so every phase): plain `ran 4693 of 12614 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 107 s`, asan `ran 3873 of 12614 tests (... flavors: asan ...) in 191 s`, tsan `ran 3497 of 12614 tests (... flavors: tsan ...) in 263 s`, all passed, after the review's fixes. Clang (full), GCC (full, `build/check-gcc`), unity off (the foundation base, the tool, its tests, `process_child`), the shared-library build, the bootstrap: clean.
- Docs: `docs/guide/platform-os.md` ("Child processes"), `docs/guide/build-tool.md`, the regenerated reference (`docs/reference/platform-os.md` and `README.md`, `symbols.txt`); `ctest -L docs` 13 of 13.
- **Moved here from Day 512 on 2026-11-30** (before the configurations, which were Day 510): compiler discovery and the probes run programs (`--version`, vswhere, xcrun, the sanitizer test compiles), so the child-process wrapper comes first.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 9 findings (4 important, 5 nits), all verified and fixed or narrowed.

1. **Important, fixed:** on a failed Windows spawn the cleanup closed a pipe's write handle two or three times (the child's stream is the same handle; nulling one before comparing the other). It now closes each distinct handle once, decided before any is nulled. Not compiled here (`KNOWN-ISSUES.md`).
2. **Important, fixed:** the POSIX setup calls return their error instead of setting `errno`, so a failed file action could leave `code` at 0 and `Spawn` report success with no child. The first nonzero return is kept and stops the spawn. While fixing it, the tests caught a slip in the change itself (`Inherit` returned `true`, error 1), fixed before the final runs.
3. **Important, fixed:** the Windows environment block used `\n` as a stand-in for NUL, so a value holding a newline became several entries. Each entry is now converted on its own, followed by a real NUL.
4. **Important, fixed:** a relative program path with a working directory resolves against the child's directory on POSIX and the parent's on Windows. Both now refuse it (`BadOptions`; the rule is `Detail_RelativeProgramWithDirectory`, shared), documented in the header and the guide. Test: in `Process: a program that does not exist, and options that make no sense`.
5. **Nit, fixed:** on Windows the job's kill-on-close ended a child's own processes even after a normal end; the limit is lifted once the child is reaped, as POSIX leaves them alone (documented).
6. **Nit, narrowed:** the promise that a pipe is never inherited holds among children started through `os::Process`; on macOS and Windows a child started another way at the same moment may still inherit one. The header and the guide say so.
7. **Nit, fixed in part:** Windows `CollectOutput` looped forever on a read error: a failed read now ends that stream. Its `Sleep(1)` polling latency is recorded for measurement on the PC (`KNOWN-ISSUES.md`, Day 533).
8. **Nit, fixed:** `ParseDepfile` let a target of another rule (a generated header) be a dependency, and left partial lists on failure. Both fixed; tests `a generated header that is a target is not a dependency` and `... nothing is appended`.
9. **Nit, fixed:** duplicate checks were quadratic in the number of headers; a hash set now sits beside the ordered list.

### Security review follow-up (2026-11-30, after the day's commit)

The automatic security review of the committed day found 2 issues, both in the Windows backend, both fixed:

1. **Untrusted search path (CWE-426/427):** with `search_path`, `CreateProcessW` got no application name and searched the current directory and the system directories before `PATH`, so a program planted in the current directory could run instead. The backend now resolves a bare name itself, in the absolute entries of the child's `PATH` only (the options' `PATH` if they set one), as given and with `.exe`, and always passes an absolute application name; nothing found is `NotFound`.
2. **Argument injection through batch files (CWE-78/88):** Windows runs `.bat` and `.cmd` files through `cmd.exe`, which reads the command line by its own rules, so arguments quoted for `argv` could run commands. `Spawn` refuses a batch file (`BadOptions`), checked on the resolved path, any case, after the trailing dots and blanks Windows ignores. The rule (`Detail_IsWindowsBatchFile`) is in the neutral file and tested on every platform: `Process: the batch files Windows would hand to cmd.exe are recognized`.

Not compiled on Windows yet (`KNOWN-ISSUES.md`). The POSIX backend's `posix_spawnp` keeps the platform's own `PATH` rules (an empty entry is the current directory, as for the shell); the build tool passes absolute compiler paths from its discovery (Day 511). Runs after the fix: `vsebuild_tests` `[process]` plain, asan, tsan passed; `ran 4694 of 12617 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 97 s`, all passed; `ctest -L docs` 13 of 13; the gates (41) passed; GCC and unity off clean.

The second security review (of the follow-up) found 2 more ways around the batch-file check, both fixed:

3. **Path normalization (validator/consumer differential):** Windows folds `run.bat\.` and `run.bat\x\..` to `run.bat` before running it, but the check saw a name ending in `.` or `..`. `Detail_IsWindowsBatchFile` now folds `.` and `..` segments first, and the Windows backend checks, and passes to `CreateProcessW`, the full path `GetFullPathNameW` gives, so the check and the system see one string. Tests: `run.bat\.`, `run.bat/.`, `run.bat\x\..` and two more cases.
4. **Embedded NUL:** a `StringView` holding a NUL would be cut short as a C string (`run.exe\0.bat`). `Spawn` refuses a NUL in the program, an argument, an environment entry, the working directory or an output file, on every platform (`Detail_HasEmbeddedNul`). Test: `Process: a NUL inside any text of the options is refused` (the first case reached the system as `run.exe` before).

Runs after the fix: `vsebuild_tests` `[process]` plain, asan, tsan passed (12 cases); `ran 4695 of 12620 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 96 s`, all passed; `ctest -L docs` 13 of 13; the gates (41) passed; GCC and unity off clean.

