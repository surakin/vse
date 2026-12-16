# Phase 30 / Day 567 — macOS: Navigation on the Mac (the user's day)

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-565.

As the Windows day, on the Mac (x86-64 under Rosetta 2 for the bit-equal hashes, arm64 natively).

## Tasks

- [ ] Pull, `./bootstrap.sh`, `vsebuild configure macos-clang-x86_64` and `macos-clang-arm64`, build the phase's targets in both unity modes.
- [ ] Run `scripts/test-phase.sh --affected` (plain): the x86-64 tree's golden blob and state hashes equal Linux's (the determinism rule's claim); the arm64 tree's hashes are compared and any difference is recorded as a fact in `KNOWN-ISSUES.md` (the rule guarantees x86-64 only, as physics does).
- [ ] The demo window with Metal, the debug draw and the screenshot test.
- [ ] Record the `ran X of Y` lines; commit and push.

**Done:** The phase builds on both Mac architectures and the x86-64 hashes equal Linux's.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
