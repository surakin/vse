# Phase 29 / Day 535 — CI on `vsebuild` and the Switch

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Days 532-534.

`vsebuild` becomes the build the project names; CMake stays in the tree, unused by the rules, until the user decides.

## Tasks

- [ ] `.github/workflows/ci.yml`: every job bootstraps (`./bootstrap.sh`, or `bootstrap.ps1` on Windows), configures the job's configuration and runs `vsebuild test --all --no-display`; CMake and Ninja are no longer installed by the workflow; one run green on all three runners (or failing only on the known CI issues of `KNOWN-ISSUES.md`), its run number recorded.
- [ ] `CLAUDE.md`: every command that names CMake, a preset, a build tree `build/<preset>` or ctest is rewritten for `vsebuild` (the test rules, the docs rule's `cmake --build ... --target docs`, the unity rule's `SKIP_UNITY_BUILD_INCLUSION` (now a build-file key), the warnings rule's `cmake/EngineCompilerOptions.cmake` (now the tool's option table), the platform sections' build and test commands); a section "The build is `vsebuild`" says where build files are allowed and what they must say.
- [ ] `BUILD.md`: CMake and Ninja move to "needed only until CMake is deleted"; the bootstrap is the first step on each platform.
- [ ] `docs/guide/building-and-testing.md` and `docs/guide/linux.md`, `windows.md`, `macos.md`: the build and test commands are `vsebuild`'s; `scripts/test-phase.sh` becomes a wrapper over `vsebuild test` (kept for muscle memory, or removed: the day decides and records it).
- [ ] `STATUS.md`'s build and test commands are `vsebuild`'s.
- [ ] From this commit on, a day is built and tested with `vsebuild`; CMake is not maintained further (a change that breaks it is acceptable and noted), so the next days need not keep both green.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** CI, `CLAUDE.md`, `BUILD.md`, the guides and `STATUS.md` all use `vsebuild`; CI is green on all three runners without CMake.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
