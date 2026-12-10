# Phase 29 / Day 538 — Speed Work Before CMake Goes

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 536.

The user saw the speed report and asked for speed work first (2026-12-10). This day takes the two slow spots the report
left: a no-change build close to its 1 s target, and builds that do not settle at once after a clean one.

Where Day 536 left it (spec Appendix B): no-change 0.97 s on the PC (scan about 0.5 s, up-to-date checks 0.2 s, state load
0.13 s, plan 0.03 s), 0.85 to 1.08 s on the Mac (a quarter of it reading a 46 MB state file), 0.47 s on Linux. After a clean
build, Linux's next build took 11 s and the third still ran 132 commands (the `generate` steps); the Mac's first build
after a clean one took 2.1 to 8.8 s; the PC's was empty.

## Tasks

- [ ] **Before:** on the day's machine, the no-change build timed by phase (scan, plan, state load, checks, state write) and
  the commands of each build after a clean one listed with the reason each ran, recorded here.
- [x] **Builds settle (Linux, 2026-12-10; the Mac's first build after a clean one is not rechecked):** the cause of the commands run after a clean build found on Linux (and on the Mac) and fixed, so the
  first build after a clean one runs no command. A regression test in `tests/vsebuild` for each cause, shown to fail without
  its fix.
- [ ] **Build state:** each path is written once and records name it by number (every record lists its headers by full path
  today). The format's version changes, so an older state is dropped and the tree rebuilds once. Tests: write and read back,
  a damaged and a cut-short table, the journal of a killed build, an old version refused. State size and load time before and
  after recorded here.
- [ ] **Scan:** an include candidate under a scanned directory that the listing does not hold is answered without asking
  the file system (with a test for the cases the listing cannot answer: `..` in the path, `fixtures/`, a directory outside
  the scanned ones), and the files are read by jobs in a fixed order of results. Time before and after recorded here.
- [ ] **After:** Day 536's measurements of `vsebuild` repeated on the day's machine (median of three) and added to Appendix B.
  Aim: no-change under 0.7 s there. A miss is recorded with its profile, not worked on past this day.
- [ ] **The other machines:** the shared changes of this day and of Day 536's PC part are built, tested (`-L phase29`) and
  the no-change build timed on each machine, or listed in `KNOWN-ISSUES.md` with the machine that owes it.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `--affected` at the end,
  plain, asan and tsan (the day touches concurrency); the final `ran X of Y` lines quoted here. Warnings clean in both unity
  modes and with both compilers of the machine.
- [ ] **Documentation:** `docs/guide/build-tool.md` updated for the state file and the scan.
- [ ] **Day review:** `/code-review high` on the day's diff; the outcome recorded below and in `STATUS.md`.
- [ ] The figures are shown to the user and the go-ahead to delete CMake is asked; the answer is recorded here and in the
  phase file's Decisions. **Day 539 does not start without it.**
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated; commit and push.

**Done:** A build after a clean one runs nothing, the no-change figures are in the spec, and the user has answered whether
CMake is deleted.

## Progress

**Builds settle (2026-12-10, Linux):** after a clean build the second build ran 89 commands and the third 63 (LuaJIT: `buildvm_arch.h`, the `lj_*def.h` files, what they feed, `libluajit.a` and every program linking it). One cause: a header a command reports is recorded as "never matches" when its time is within 20 ms before the command's start (a guard against an edit during the command), and a header a command of the same build generated just before is always inside that window. Fix: such a header (found also when the compiler spells its path with `..`) is exempt when the command that wrote it ended before the reader started. Test `a header a command of the build wrote just before ...` (both spellings) fails without the fix. After the fix: clean 20.6 s (plain, warm), then 0 and 0 commands.

## Notes

- Not in this day: a one-file change runs more commands than under CMake (135 against 117 on the PC) and is still faster;
  the link phase of a clean build runs more processes than there are jobs. Neither misses a target.

## Post-implementation code review

(To be filled in when the day is done.)
