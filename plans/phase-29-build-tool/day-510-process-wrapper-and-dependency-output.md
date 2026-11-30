# Phase 29 / Day 510 — `os::Process` and the Compilers' Dependency Output

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 509.

The executor needs to start compilers and read what headers they used; the foundation has no general child-process API yet (the death tests start their own), so it gets one first (CLAUDE.md: add the wrapper before using it).

## Tasks

- [ ] `os::Process` in `engine/foundation/os/process.h` (public: in `docs/reference/modules.txt` with the `os` module): `Spawn(ProcessOptions) -> Result<Process>` with the program, the arguments (no shell), the environment (inherit plus overrides, or replace), the working directory, stdout and stderr to a pipe, to the console or to a file, and stdin closed; `Wait`, `TryWait`, `Kill`, the exit code or the terminating signal; `///` docs with `Fails:` labels.
- [ ] Backends: `os/posix/process.cpp` (`posix_spawn` with file actions, `waitpid`), `os/windows/process.cpp` (`CreateProcessW` with a quoted command line built by the Windows quoting rules, inheritable pipe handles only for the child, a job object so a killed build kills its children), written today and run on Day 533; macOS shares the posix backend. `engine/foundation/os/BACKEND.md` (or the debug one, if that is where the list lives) gains the entry, and its list test stays green.
- [ ] The death-test helper and the crash tests keep their own spawning (they run inside crash rules); `cmdline_access_check` allow list entry for the code that builds a child's `argv`, with its reason.
- [ ] `tools/vsebuild/deps/`: the Make-syntax depfile parser (`-MD -MF`: escaped spaces, `$$`, line continuations, several targets, phony targets) and the `/showIncludes` reader (the `Note: including file:` prefix, which is localized: detected from a probe compile of a file that includes a known header, as Ninja does).
- [ ] Tests: spawning (`true`/`false` equivalents built as test helpers, a child that writes a lot to both pipes without deadlocking, a child that is killed, environment override, working directory), the Windows quoting rules (table of argument to command line), depfile edge cases, `/showIncludes` with a German and an English prefix from fixtures.
- [ ] `os::Process` used by nothing else in the engine yet; the shared-library build (`-DENGINE_BUILD_SHARED=ON`) still links (it is foundation code).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `os::Process` starts, reads, waits for and kills children on Linux, documented and tested in all three flavors; both dependency formats parse their fixtures.

## Notes

- **Moved here from Day 512 on 2026-11-30** (before the configurations, which were Day 510): compiler discovery and the probes run programs (`--version`, vswhere, xcrun, the sanitizer test compiles), so the child-process wrapper comes first.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
