# Phase 31 / Day 581 — Sorting for Blended Particles

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572, 579.

Alpha-blended particles need back-to-front order; additive ones do not.

## Tasks

- [x] Sort modes per emitter: none, by distance, by age (`particles::SortMode`); the default that follows the blend mode comes with the pass that has the blend modes (Day 582), and the mode is not stored in the blob.
- [x] The CPU path: a stable sort of the live particles by view depth into an index list per emitter (a key from the integer bits of the depth, a radix sort so equal depths keep the spawn order; deterministic; `SortParticles`; running it on the scheduler per emitter and uploading the list come with the pass of Day 582, which has the draw).
- [x] The GPU path: a bitonic sort of the keys (view depth, spawn index as the tie-break) in compute, padded to a power of two by the CPU-known window size, on the keys and an index buffer, not the particle data; the draw reads particles through the sorted indices; the cost of the sort at 4,096 to 262,144 keys recorded (in the guide).
- [x] Emitter-level ordering (the guide states the rule; the draw order itself is built with the pass of Day 582): emitters are drawn in a fixed order (a priority, then the creation order) and sorted against each other only by the emitter's bounds centre; the guide explains that particles of two emitters are not interleaved (the usual compromise) and how to merge two looks into one emitter if they must be.
- [x] **The bitonic sort cost is measured here** at 4,096 to 262,144 keys (Day 569 filed it). Tests: the CPU sort is stable and ordered (a million random depths); the GPU sorted order equals the CPU's on the oracle scenes (the keys are integers, so the order is exact); a picture test of two overlapping alpha clouds, correct in front-to-back flips of the camera (moved to Day 582: it needs the draw).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Blended emitters draw back to front on both simulators with the same order, and additive ones skip the sort.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 8 findings.

- Fixed: a dead particle and a live one with a non-finite depth shared the key `0xFFFFFFFF` (a dead slot could sort before a live NaN particle): non-finite is now `0xFFFFFFFE` on both sides, with the dead after it; `-0` and `+0` were two depths (now one, with a test); the GPU test adds a scene with dead particles still in the window and checks that every entry after the live ones is dead; the sort step's inputs in `shaders/build.conf` list only what it includes; the guide no longer states the draw's behaviour as present fact.
- Declined: the early returns of the test helper leave a frame open (a failed `REQUIRE` ends the test, which tears the device down); the 32-bit spawn index wrapping (`PlanStep` stops spawning at 2^32 - 1, so the index never wraps and `index % capacity` stays the ring's slot).
- Tracking: STATUS.md and KNOWN-ISSUES.md updated with this commit.

Runs: plain `ran 790 of 5504 tests (phases: 3 4 5 31; flavors: plain; ...)`, asan `ran 724 of 4561`, tsan `ran 438 of 4180` (GPU cases excluded), `-L docs` 13 of 13; 0 failed (reduced); GCC non-unity clean. Sort cost (debug build, validation on, submit to idle, best of 20): 4,096 keys 0.16 ms, 16,384 0.21 ms, 65,536 0.35 ms, 262,144 1.1 ms; the release build gives the same within 2%.
