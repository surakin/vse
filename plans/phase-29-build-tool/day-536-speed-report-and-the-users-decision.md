# Phase 29 / Day 536 — The Speed Report and the User's Decision

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 535.

The user asked to see the numbers before the final decision; this day measures them and waits for it.

## Tasks

- [ ] On each machine (Linux, the PC, the Mac): the four measurements of the baseline (clean build, no-change build, one module file, one foundation header; median of three) for `vsebuild`, for the configurations measured with CMake on Days 506, 533 and 534; the PC and Mac numbers measured there and committed from there. **The PC's CMake baseline (`windows-msvc`) is measured here too, before the `vsebuild` figures and on mains power** (moved from Day 533 by the user, 2026-12-05).
- [ ] `docs/superpowers/specs/2026-11-29-build-tool-design.md`, `## Appendix B: speed`: a table, CMake with Ninja beside `vsebuild`, per machine and measurement, with the targets of the spec (no-change under 1 s, clean within 10 percent, one file rebuilds only its users) marked met or not, and for each miss what the profile shows (where the time goes).
- [ ] The report is shown to the user, with a recommendation (delete CMake, or first fix named slow spots). **Day 538 does not start until the user has decided** (the decision and its date recorded here and in the phase file's Decisions).
- [ ] If the user asks for speed work first, it is planned as new day files inserted before Day 538 (renumbering the days after it in the same commit).
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated; commit and push (a measuring day: no `/code-review` unless code changed).

**Progress (2026-12-09, Linux):** the `vsebuild` figures for Linux are in the spec (Appendix B) with the profile of the no-change build; the PC and the Mac and the PC's CMake baseline are open; the report is shown to the user and the decision is awaited.

**Done:** The speed table is in the spec for all three machines, and the user's decision on deleting CMake is recorded.

## Notes

- **From Day 515:** with `slangc` installed, CMake's first build after a clean build re-runs every shader mint and
  recompiles what includes the shaders (Appendix B). Take the no-change figure from the third build after a clean one, for
  both tools.

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
