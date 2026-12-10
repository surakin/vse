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

- [x] **Before (Linux):** on the day's machine, the no-change build timed by phase (scan, plan, state load, checks, state write) and
  the commands of each build after a clean one listed with the reason each ran, recorded here.
- [x] **Builds settle (Linux, 2026-12-10; the Mac's first build after a clean one is not rechecked):** the cause of the commands run after a clean build found on Linux (and on the Mac) and fixed, so the
  first build after a clean one runs no command. A regression test in `tests/vsebuild` for each cause, shown to fail without
  its fix.
- [x] **Build state (Linux):** each path is written once and records name it by number (every record lists its headers by full path
  today). The format's version changes, so an older state is dropped and the tree rebuilds once. Tests: write and read back,
  a damaged and a cut-short table, the journal of a killed build, an old version refused. State size and load time before and
  after recorded here.
- [x] **Scan (Linux):** an include candidate under a scanned directory that the listing does not hold is answered without asking
  the file system (with a test for the cases the listing cannot answer: `..` in the path, `fixtures/`, a directory outside
  the scanned ones), and the files are read by jobs in a fixed order of results. Time before and after recorded here.
- [x] **After:** Day 536's measurements of `vsebuild` repeated on the day's machine (median of three) and added to Appendix B.
  Aim: no-change under 0.7 s there. A miss is recorded with its profile, not worked on past this day.
- [x] **The other machines (the Mac and the PC, 2026-12-10):** the shared changes of this day and of Day 536's PC part are built, tested (`-L phase29`) and
  the no-change build timed on each machine, or listed in `KNOWN-ISSUES.md` with the machine that owes it.
- [x] **Runs on Linux (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `--affected` at the end,
  plain, asan and tsan (the day touches concurrency); the final `ran X of Y` lines quoted here. Warnings clean in both unity
  modes and with both compilers of the machine.
- [x] **Documentation:** `docs/guide/build-tool.md` updated for the state file and the scan.
- [x] **Day review (Linux part):** `/code-review high` on the day's diff; the outcome recorded below and in `STATUS.md`.
- [x] The figures are shown to the user and the go-ahead to delete CMake is asked; the answer is recorded here and in the
  phase file's Decisions. **Day 539 does not start without it.**
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated; commit and push.

**Done:** A build after a clean one runs nothing, the no-change figures are in the spec, and the user has answered whether
CMake is deleted.

## Progress

**Builds settle (2026-12-10, Linux):** after a clean build the second build ran 89 commands and the third 63 (LuaJIT: `buildvm_arch.h`, the `lj_*def.h` files, what they feed, `libluajit.a` and every program linking it). One cause: a header a command reports is recorded as "never matches" when its time is within 20 ms before the command's start (a guard against an edit during the command), and a header a command of the same build generated just before is always inside that window. Fix: such a header (found also when the compiler spells its path with `..`) is exempt when the command that wrote it ended before the reader started. Test `a header a command of the build wrote just before ...` (both spellings) fails without the fix. After the fix: clean 20.6 s (plain, warm), then 0 and 0 commands.

**Linux part (2026-12-10).** Before: no-change 0.33 to 0.48 s (scan 164 ms, plan 18, state load 44, checks 60), state 14.0 MB, second and third builds after a clean one 89 and 63 commands. After: no-change 0.29 to 0.31 s (scan 94, plan 18, state load 50, commands 60), state 5.5 MB, 0 and 0 commands. The state's format is version 2 (a path table per file; a state of version 1 is dropped with a note and the tree rebuilds once). `--times` prints the parts. Checks: warnings clean in both unity modes with Clang and GCC (the tool's targets); `--affected` plain `ran 4861 of 5062 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 133 s` (4681 passed, 0 failed, 180 skipped); asan `ran 4014 of 4188 ... in 229 s` (3963 passed, 0 failed); tsan `ran 3643 of 3817 ... in 257 s` (3597 passed, 0 failed). Still to do: the PC and the Mac (build, `-L phase29`, no-change timing), the Mac's first build after a clean one, the user's decision on deleting CMake.

**The Mac (2026-12-10, Apple M6, 12 CPUs, plain flavor, unity on; `vsebuild` only: CMake was measured on Day 536).** Clean build 39.1 s (arm64) and 40.7 s (x86-64); the second and third builds after it run **no command** (0.42 s, 0.39 s; before: 8.8 s and 2.3 s arm64); no-change **0.41 s** (arm64) and **0.42 s** (x86-64) (was 0.9 s the same morning, 2.3 s before that); one module file 6.1 s and 6.8 s; a foundation header 28.8 s and 29.0 s (the machine was quieter than on Day 536's run; the times of the two days differ by that, the no-change figure by the work of this day). `-L phase29` on the CMake arm64 tree: 648 of 648 passed. `vsebuild test --all --flavor plain`: arm64 `ran 4887 of 4887 tests (phases: all; flavors: plain; display: included; crash tests: included; soak: included)`, the two new failures below fixed (the first full run: 4731 passed, 5 failed, `ran 4888 of 4888 ... in 314 s`); x86-64 `ran 4886 of 4886 tests (...same...) in 458 s`, 4709 passed, 25 failed, 152 skipped: the same 25 as Day 534 (3 CoreAudio, the 8 Rosetta crash cases and `metal_autorelease_pools`, 13 tests that start `xcrun` shims). Found on the Mac and fixed: (1) `tests/scene`, `tests/rhi` and `tests/renderer` left the `[gpu]` cases out of the tsan flavor on every platform, CMake only on Linux (Metal's run under TSan): the new flavor keys `linux_`/`windows_`/`macos_test_exclude_tags`, `test_phase_labels` passes again; (2) `debug_stack_trace_stripped` (ported on Day 532 for Linux and macOS) fails on a Mach-O: the stripped copy keeps its exported names (`entries[0].function` is `_...`); CMake never ran it on macOS (its macOS branch returns before it), so it is `platforms = linux`, as CMake. CMake's `vsebuild_tests` lists `clean_test.cpp` and `tools/vsebuild` lists `exec/clean.cpp`. `compare-cmake` against fresh CMake trees (unity on; `--flavor plain --flavor asan --flavor tsan`; without the flavors named it compares the plain objects only and reports every sanitized one as missing): arm64 `3791 compiles and 288 links compared; 11211 listed differences, 0 not listed, 0 stale entries`, x86-64 `... 11127 ..., 0 not listed, 0 stale entries`, after listing the docs-samples link program in `cmake_differences_macos.txt`. Not done: unity off, asan and tsan runs on the Mac (the standing rule).

**The PC (2026-12-10, `windows-msvc`).** The day's code did not compile with MSVC (a local `listed` hid another in `scan.cpp`: warning C4456 as an error); renamed. Builds did not always settle: `cl /showIncludes` spells headers with backslashes, so the lookup of the command that wrote a header never matched; the paths are now stored with forward slashes (test case in `a header a command of the build wrote just before ...`, shown to fail without the fix). Figures are in Appendix B: no-change 0.56 s. MSVC and clang-cl build the tool clean with unity on and off; `ran 440 of 8900 tests (phases: 29; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, 440 passed. Not run on the PC: the rest of the suite.

**Decision (the user, 2026-12-10): "Not yet".** CMake is not deleted for now; Day 539 waits for the user's go-ahead.

**The go-ahead (the user, 2026-12-10, later):** "time to delete cmake".

## Notes

- Not in this day: a one-file change runs more commands than under CMake (135 against 117 on the PC) and is still faster;
  the link phase of a clean build runs more processes than there are jobs. Neither misses a target.

## Post-implementation code review

(Linux part, `/code-review high`: 6 findings.) Fixed: a path below a link to a directory is asked of the file system (the listing does not enter links; test added); a journal write that failed stops further appends, so no record names a path number its file never defines; `--times` prints only for a build that ran and was not stopped (documented); the `ListedTrees` comment names `AddFile`. Declined: case folding on Linux volumes that ignore case (vfat, exFAT, casefolded ext4: the choice is by platform, written in the guide); one scheduler for both scan reads (the whole scan is 94 ms with two).

(Mac part, `/code-review high` on the flavor keys: 7 findings.) Fixed: the platform test is outside the item loop; the guide's key table names the keys. Declined: the tsan `[gpu]` cases now run on macOS on purpose (that is what CMake does there, since Phase 21 Day 307; the old shared key was the bug; they ran in this day's plain run only: the sanitizer runs on the Mac are not made, `KNOWN-ISSUES.md`); `debug_stack_trace_stripped` is not lost on macOS (CMake never ran it there; recorded in `KNOWN-ISSUES.md`); the target-level `test_exclude_tags` has no platform forms (no build file needs one; add when one does); `expected-windows.txt` is unchanged and its test passes (the Windows scan keeps neither platform's tags); `STATUS.md`, `KNOWN-ISSUES.md` and this file are in the same commit.

(PC part, `/code-review high` on the two Windows fixes: no findings.)
