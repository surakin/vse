# Phase 34 / Day 629 — Assets: Models and Animations

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 628.

The level kit, characters, weapons and props are minted assets.

## Tasks

- [ ] The files used from the fetched packs are placed under the game's `assets/`, with their licence files.
- [ ] Import and mint every model used, by a script or build step that gives the same bytes on a second run.
- [ ] Fix in `engine/asset_import` what the Day 625 spike found, each with a test on a small file made for it (not a file of the packs).
- [ ] Look at every model in `model_viewer`; record what cannot be fixed today in `KNOWN-ISSUES.md`.

**Done:** Every model of the design loads from the pak, the animated characters animate, and minting twice gives identical bytes.

## Post-implementation code review

(To be filled in when the day is done.)
