# Phase 34 / Day 629 — Assets: Models and Animations

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 628.

The level kit, characters, weapons and props are minted assets.

## Tasks

- [ ] The files used from the fetched packs are placed under the game's `assets/`, with their licence files.
- [ ] Import and mint every model used, by a script or build step that gives the same bytes on a second run.
- [ ] Tried early (2026-12-22): a Mini Characters soldier and the Survivors `run` animation are refused with "the clip's measured error is above the limit" (`engine/asset/clip.cpp`, `ClipLimits`), at any `--scale` and `--clip-rate` (rotation error 0.29 and 0.067 degrees against a limit of 0.05; translation is within its limit); static level pieces and the Survivors character mesh import. Find the channel and the cause before changing a limit. The Survivors meshes also lose `COLOR_1` with a warning.
- [ ] The `open` and `close` animations of `gate-door` and the crates are dropped ("the node is no joint of a skin"): import them for nodes without a skin, or animate the doors in the game; decide and do it.
- [ ] Fix in `engine/asset_import` what the Day 625 spike found, each with a test on a small file made for it (not a file of the packs).
- [ ] Look at every model in `model_viewer`; record what cannot be fixed today in `KNOWN-ISSUES.md`.

**Done:** Every model of the design loads from the pak, the animated characters animate, and minting twice gives identical bytes.

## Post-implementation code review

(To be filled in when the day is done.)
