# Phase 29 / Day 536 — The Speed Report and the User's Decision

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 535.

The user asked to see the numbers before the final decision; this day measures them and waits for it.

## Tasks

- [x] On each machine (Linux, the PC, the Mac): the four measurements of the baseline (clean build, no-change build, one module file, one foundation header; median of three) for `vsebuild`, for the configurations measured with CMake on Days 506, 533 and 534; the PC and Mac numbers measured there and committed from there. **The PC's CMake baseline (`windows-msvc`) is measured here too, before the `vsebuild` figures and on mains power** (moved from Day 533 by the user, 2026-12-05).
- [x] `docs/superpowers/specs/2026-11-29-build-tool-design.md`, `## Appendix B: speed`: a table, CMake with Ninja beside `vsebuild`, per machine and measurement, with the targets of the spec (no-change under 1 s, clean within 10 percent, one file rebuilds only its users) marked met or not, and for each miss what the profile shows (where the time goes).
- [x] The report is shown to the user, with a recommendation (delete CMake, or first fix named slow spots). **Day 539 does not start until the user has decided** (the decision and its date recorded here and in the phase file's Decisions).
- [x] If the user asks for speed work first, it is planned as new day files inserted before Day 539 (renumbering the days after it in the same commit).
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated; commit and push (a measuring day: no `/code-review` unless code changed).

**Decision (the user, 2026-12-10):** speed work before CMake goes. Planned as [Day 538](day-538-speed-work.md); the go-ahead to delete CMake is asked at its end.

**Progress (2026-12-10, the PC):** the CMake baseline and the `vsebuild` figures for `windows-msvc` are in the spec (Appendix B); all targets met after four fixes (a build never settled; the no-change build took 2.4 s). Every machine is now measured. The report is with the user; the decision is awaited.

**Progress (2026-12-10, the Mac):** the Mac's figures (arm64 and x86-64, CMake and `vsebuild`, plain) are in the spec (Appendix B); the no-change build was over target (2.2 to 2.4 s) and the stat cache of `executor.cpp` brings it to 0.85 to 1.08 s. The PC remains.

**Progress (2026-12-09, Linux):** the `vsebuild` figures for Linux are in the spec (Appendix B) with the profile of the no-change build; the PC and the Mac and the PC's CMake baseline are open; the report is shown to the user and the decision is awaited.

**Done:** The speed table is in the spec for all three machines, and the user's decision on deleting CMake is recorded.

## Notes

- **From Day 515:** with `slangc` installed, CMake's first build after a clean build re-runs every shader mint and
  recompiles what includes the shaders (Appendix B). Take the no-change figure from the third build after a clean one, for
  both tools.

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(Mac part, 2026-12-10, `/code-review high` on the stat cache of `executor.cpp`: 6 findings.) Fixed: a path spelled with `.` or `..` is not cached (`Producer` would not match it to its command); two threads that stat the same file keep the first answer, so every command judges one file the same way; the comment says the answer holds for the whole build (a source edited during a build is seen by the next one); a test (`a header several commands read is asked once ...`) covers a shared header's change and deletion (it passes without the change too: the change keeps the behavior). Declined: one global mutex for the cache (the profile after the change shows the wait is not the cost: 0.9 s of which the state read is a quarter; a sharded map when it shows); `kAbsent` also marking a header changed during its command (not new: `StampUnchanged` has it, filed for the decision on the state format).

(PC part, 2026-12-10, `/code-review high` on the fixes: the four angles run in one context; 1 finding.) Fixed: a loop of the cache writer rewritten for no reason. Each new test (known outputs, an unchanged header not written, a flavor never had) fails without its fix. Checked: `ran 432 of 8892 tests (phases: 29; flavors: all)`, 432 passed; the tool and its tests build with unity off (MSVC) and with clang-cl. Not run: the rest of the suite, and these changes on Linux and the Mac.

(The rest of the day changed no code.)
