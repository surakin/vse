# Phase 29 / Day 521 — `test-phase.sh`'s Selection in `vsebuild test`

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 520.

The day-to-day test rules of `CLAUDE.md` move into the tool, with the same options and the same final line.

## Tasks

- [ ] `vsebuild test` options: `N` (a phase), `--current` (default; `CURRENT_PHASE`), `--affected`, `--all`, `--start-day [REF]`, `--since REF`, `--flavor plain|asan|tsan|all`, `--soak`, `--display`/`--no-display`, `--crashes`, `--dry-run`, `--jobs N`, `--no-build`; the meaning of each exactly as `scripts/test-phase.sh`'s header documents it (502 lines; read in full and ported rule by rule, the side-phase handling included).
- [ ] `--affected`: the base (in the script's order of rules, printed first), the changed paths from `git` (run through `os::Process`; `git` is a development prerequisite already), `tests/module_map.txt` with the longest match, an unmapped path an error before building, and the widening rules with build files in place of CMake files: a change to the tool, a `build.conf` line edited or removed, `third_party/`, an `engine/foundation` header, the phase map or the module map widens to everything; a build file or map change that only adds lines selects its own phases.
- [ ] The final line exactly as today: `ran X of Y tests (phases: ...; flavors: ...; display: ...; crash tests: ...; soak: ...)`, and the full run's time recorded in `<build>/.last-full-run` for `--all --flavor all` with nothing left out.
- [ ] Warnings for long tests (over 30 s, 60 s sanitized, not labelled `soak`), as the script prints them.
- [ ] `scripts/test-phase.sh` becomes a wrapper that calls `vsebuild test` when given `--vsebuild` (and the CMake path otherwise, until Day 535).
- [ ] The `test_phase_script*` tests (they test the script's selection with planted git histories): their cases run against `vsebuild test --dry-run` too and must give the same selection; the CMake-script checks they use are ported on Day 530.
- [ ] The build-plan tests (`test_phase_script_build_plan_*`) assert the build command `test-phase.sh` runs (`cmake --build ...` today): their expectations change to `vsebuild build --flavor ...` together with the script's `--vsebuild` path; their port is finished on Day 530 (inventory tests E30).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild test --affected`, `--all` and a phase number select, build and run what `test-phase.sh` does, with the same final line, proven by the selection tests.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
