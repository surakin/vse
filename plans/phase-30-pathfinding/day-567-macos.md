# Phase 30 / Day 567 — macOS: Navigation on the Mac (the user's day)

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-565.

As the Windows day, on the Mac (x86-64 under Rosetta 2 for the bit-equal hashes, arm64 natively).

## Tasks

- [x] Pull, `./bootstrap.sh`, `vsebuild configure macos-clang-x86_64` and `macos-clang-arm64`, build the phase's targets in both unity modes.
- [x] Run `scripts/test-phase.sh --affected` (plain): the x86-64 tree's golden blob and state hashes equal Linux's (the determinism rule's claim); the arm64 tree's hashes are compared and any difference is recorded as a fact in `KNOWN-ISSUES.md` (the rule guarantees x86-64 only, as physics does).
- [x] The demo window with Metal, the debug draw and the screenshot test.
- [x] Record the `ran X of Y` lines; commit and push.

**Done:** The phase builds on both Mac architectures and the x86-64 hashes equal Linux's.

## Results (the Mac, Apple M6, 2026-12-17)

- Built both trees (`macos-clang-x86_64`, `macos-clang-arm64`) in unity mode and `--unity=off` (`build/vse-macos-*-nounity`): warnings as errors, 0 failed.
- `scripts/test-phase.sh --affected`: x86-64 (Rosetta 2) `ran 252 of 5071 tests (phases: 30; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 51 s`, 252 passed; arm64 `ran 252 of 5072 tests (same) in 26 s`, 252 passed. The pinned values (the fixture blob's golden hash `0x40fb58aa3c206dcd`, the state hashes of the crowd, system and demo tests, the demo's `8bf2429c967770e7` at 1, 2, 4 and 16 threads) are equal on both architectures and equal to Linux's: the arm64 tree gives the same bits as well, so nothing is recorded against the rule.
- `scripts/test-phase.sh --all` (arm64, plain): `ran 5072 of 5072 tests (phases: all; flavors: plain; display: included; crash tests: included; soak: included) in 264 s`, 4916 passed, 4 failed, 152 skipped: the 3 CoreAudio device tests (known) and `Throughput scales with participant count` (known flaky; passed on rerun alone).
- The demo and benchmark are headless, and the debug draw's GUI panel and screenshot test were not built on Day 564 (`KNOWN-ISSUES.md`), so there is no window or Metal run for navigation to make. Not run: asan and tsan on the Mac (the standing rule), the x86-64 `--all` run.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

No code changed on this day (a run and a record), so no `/code-review`.
