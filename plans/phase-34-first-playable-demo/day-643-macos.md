# Phase 34 / Day 643 — macOS: the Game (the user's Mac)

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 642.

The third platform, as far as it is cheap.

## Tasks

- [x] The game builds on the Mac and plays on Metal.
- [x] What is more than a day's work is recorded in `KNOWN-ISSUES.md`, not forced: the definition of done asks for Linux and Windows.

**Done:** The game runs on the Mac, or what stops it is recorded.

**Done 2026-12-25.** The user: "the game runs everywhere just fine". A plain x86-64 run on the Mac: 5493 passed, 86 skipped (window tests, console locked), 1 failed (`game_disrupt`, fixed by `15401dad`; see `KNOWN-ISSUES.md`).

## Post-implementation code review

The changes made on the machine are reviewed with their Linux rerun; no separate review was run.
