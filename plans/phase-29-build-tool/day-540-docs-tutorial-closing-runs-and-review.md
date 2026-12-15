# Phase 29 / Day 540 — Docs, the Tutorial, the Closing Runs and the Phase Review

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 539.

Close the phase: the user-facing writing, the whole suite in every flavor, and the uncapped review.

## Tasks

- [x] `docs/guide/build-tool.md` completed: the mental model (the scan, the module map, the optional build file, configurations, flavors, the state file), every command and option, the build file keys, the test markers, the named features, the probes, troubleshooting (`vsebuild explain` first; a damaged state file; a missing compiler), and a compiled sample where the guide shows code.
- [x] (at `docs/tutorials/build-the-engine-with-vsebuild.md`, where the tutorials live; cross-compiling is described as it is: another operating system is refused, the macOS processor pair works) A tutorial, `docs/guide/tutorial-build-tool.md`: from a fresh clone to a running demo; adding a new module (no build file needed: the map line and the sources); adding a test with a soak marker; adding a vendored library with a `build.conf`; cross-compiling as a configuration.
- [x] `PLAN.md`: assumption #8 rewritten as built (the tool, its rules, where build files are allowed), the roadmap row marked complete, the repository layout's `/tools` line naming `vsebuild`; the IDE project generators (Visual Studio, Xcode) recorded as a future item with the user's words.
- [x] `scripts/test-phase.sh --all --flavor all` as `vsebuild test --all --flavor all` (every flavor, nothing left out) on Linux, plus `vsebuild test -L docs`; the final lines recorded; the PC's `--all --flavor all` (plain, asan) and the Mac's plain run recorded, or listed in `KNOWN-ISSUES.md` with the machine that owes them.
- [x] **The end-of-phase review (uncapped):** `/code-review high --max-findings all` over the whole phase's diff (from the commit before Day 506 to the working tree); every finding verified and fixed (with a regression test shown to fail without the fix) or declined with a reason; the count and the outcome recorded under "Post-implementation code review".
- [x] `CURRENT_PHASE` stays 29 until the next phase's first day changes it; `STATUS.md` says the phase is complete; `KNOWN-ISSUES.md` current; commit and push.

**Done:** The guide and tutorial are written, the whole suite passes in every flavor under `vsebuild` on Linux (and the other machines' runs are recorded or listed), and the uncapped review's findings are all fixed or declined with reasons.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high --max-findings all` over `cbbed081..HEAD` (the whole phase: 1312 files): **8 findings, 6 fixed, 1 declined, 1 accepted as a documented exception.**

Fixed, each with a test shown to fail without the fix (except where noted):
1. `engine/audio/music.cpp` (a start refused as `QueueFull`): the track's fade-in segments, seek and stop, due with it, were dropped or run ahead of it, so a track could start with no fade-in or play on after a stop; the retried start also kept the old frame's offset. A refused start now moves every queued action of its slot by the same number of blocks, goes first among them, and starts at the block's first frame. Test `music: a start the full command queue refuses moves its fade-in with it`.
2. `OnlyAddedLines` skipped a removed line whose text starts with `--` (it reads `---` in the diff). It now skips only the header, up to the first `@@`. Test `a removed line that starts with two dashes is a removal`.
3. `WideningOf` now also widens a run to everything for `tools/vsebuild/graph/`, `deps/` and `configurations.cpp`; the guide says so. Checks added to the selection test.
4. `bootstrap.sh --help` stopped after line 9 of its header; it prints the whole header. `bootstrap_smoke.sh` checks the last sentence.
5. `InstanceTree::FinishMove`: the unused `moved_id` parameter and its `static_cast<void>` are gone (no test: no behavior).
6. The CI step that removes CMake could loop forever if `rm` failed; it is bounded to five tries and the check after it fails the job (no test: a workflow).

Declined: `TextureHost::FindByName` compares generations across slots, but `NextGeneration()` is one process-wide counter, so the highest generation is the newest.

Accepted as a documented exception: `/wd4324` (MSVC's padding warning for an intended `alignas`) was in the tool's option table and `bootstrap.ps1` since the Windows port without an entry in `CLAUDE.md`'s warnings rule; the rule now names it with its reason.

After the fixes: `scripts/test-phase.sh --affected --flavor all` (it ran everything because `bootstrap.sh` changed): `ran 12516 of 13067 tests (phases: all; flavors: all; display: included; crash tests: excluded; soak: excluded) in 497 s`, 12239 passed, 0 failed, 277 skipped. The crash and soak tests last ran in the full run above, before these fixes (none touches code they run).

## Runs (2026-12-15, Linux)

`scripts/test-phase.sh --all --flavor all`: `ran 13061 of 13061 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 649 s`, 12754 passed, 0 failed, 307 skipped. `--all -L docs`: 13 of 13 passed. GitHub CI (run 49615422349, plain): Linux, Windows and macOS arm64, 0 failed. The PC's plain and asan run and the Mac's plain run after the CMake deletion are in `KNOWN-ISSUES.md`.
