# Phase 31 / Day 571 — The Emitter Asset: Text Source, Blob and Minter

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Day 570, Phase 22 (the asset pipeline).

An emitter is an asset like a mesh: written as text, minted to a versioned blob, loaded and checked.

## Tasks

- [ ] The text source `.emitter.src` (key-value lines in the style of the other sources: spawn, lifetime, shape, forces, curves, gradients, the texture and the blend mode named by asset path) with a parser that reports the line and the reason of every error; a particle system (`.particles.src`) is a list of emitters with offsets and the sub-emitter links of Day 588 (fields reserved and refused by this version).
- [ ] The blob `PRTC` (`particles/particle_blob.h`): a container with a header, the emitter table, the curve and gradient pool and checksums, in the engine's blob style (little-endian, offsets not pointers, a version, the section tags reserved for later features refused as unknown); `WriteBlob` is deterministic (same inputs and tool version, the same bytes at any thread count; a golden hash is pinned).
- [ ] `ParticleBlobView::Open` checks the container, the header, every table's bounds and each description with `EmitterDesc::Validate` before anything reads it, reads in place and never aborts or allocates by a size taken from the blob; tests with truncated, bit-flipped and oversized blobs (the project's blob fuzz pattern).
- [ ] `asset_mint bake-particles` (the minter command, in the style of `bake-nav`) over a `.particles.src`, and `asset_mint particles-info` and `particles-verify` stubs that Day 591 fills; the asset kind is registered with the asset manager so a load by asset id returns the checked view; typed references to the emitter's texture and mesh assets are resolved with the manager's atomic closure load (no silent fallback).
- [ ] A sample asset `fire.particles.src`, `smoke`, `sparks` and `rain` used by the later days and the demo, minted at build time by a generated step in a `build.conf` (with the scan-wrong comment the rule demands).
- [ ] Tests and docs: the guide page gains "Authoring an emitter" (reference style) and the source's grammar; the reference is regenerated.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A `.particles.src` mints to a deterministic blob that loads checked and refuses every hostile input by value.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- The Phase 22 asset rules apply: ids stable, typed references, atomic closure load, no silent fallback, current version only (upgrades offline).

## Post-implementation code review

(To be filled in when the day is done.)
