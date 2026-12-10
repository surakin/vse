# Phase 29 / Day 540 — Docs, the Tutorial, the Closing Runs and the Phase Review

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 539.

Close the phase: the user-facing writing, the whole suite in every flavor, and the uncapped review.

## Tasks

- [ ] `docs/guide/build-tool.md` completed: the mental model (the scan, the module map, the optional build file, configurations, flavors, the state file), every command and option, the build file keys, the test markers, the named features, the probes, troubleshooting (`vsebuild explain` first; a damaged state file; a missing compiler), and a compiled sample where the guide shows code.
- [ ] A tutorial, `docs/guide/tutorial-build-tool.md`: from a fresh clone to a running demo; adding a new module (no build file needed: the map line and the sources); adding a test with a soak marker; adding a vendored library with a `build.conf`; cross-compiling as a configuration.
- [ ] `PLAN.md`: assumption #8 rewritten as built (the tool, its rules, where build files are allowed), the roadmap row marked complete, the repository layout's `/tools` line naming `vsebuild`; the IDE project generators (Visual Studio, Xcode) recorded as a future item with the user's words.
- [ ] `scripts/test-phase.sh --all --flavor all` as `vsebuild test --all --flavor all` (every flavor, nothing left out) on Linux, plus `vsebuild test -L docs`; the final lines recorded; the PC's `--all --flavor all` (plain, asan) and the Mac's plain run recorded, or listed in `KNOWN-ISSUES.md` with the machine that owes them.
- [ ] **The end-of-phase review (uncapped):** `/code-review high --max-findings all` over the whole phase's diff (from the commit before Day 506 to the working tree); every finding verified and fixed (with a regression test shown to fail without the fix) or declined with a reason; the count and the outcome recorded under "Post-implementation code review".
- [ ] `CURRENT_PHASE` stays 29 until the next phase's first day changes it; `STATUS.md` says the phase is complete; `KNOWN-ISSUES.md` current; commit and push.

**Done:** The guide and tutorial are written, the whole suite passes in every flavor under `vsebuild` on Linux (and the other machines' runs are recorded or listed), and the uncapped review's findings are all fixed or declined with reasons.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
