# Phase 34 / Day 629 — Assets: Models and Animations

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 628.

The level kit, characters, weapons and props are minted assets.

## Tasks

- [x] The files used from the fetched packs are placed under the game's `assets/`, with their licence files.
- [x] Import and mint every model used, by a script or build step that gives the same bytes on a second run.
- [x] Tried early (2026-12-22): a Mini Characters soldier and the Survivors `run` animation are refused with "the clip's measured error is above the limit" (`engine/asset/clip.cpp`, `ClipLimits`), at any `--scale` and `--clip-rate` (rotation error 0.29 and 0.067 degrees against a limit of 0.05; translation is within its limit); static level pieces and the Survivors character mesh import. Find the channel and the cause before changing a limit. The Survivors meshes also lose `COLOR_1` with a warning.
- [x] The `open` and `close` animations of `gate-door` and the crates are dropped ("the node is no joint of a skin"): import them for nodes without a skin, or animate the doors in the game; decide and do it.
- [x] Fix in `engine/asset_import` what the Day 625 spike found, each with a test on a small file made for it (not a file of the packs).
- [x] Look at every model in `model_viewer`; record what cannot be fixed today in `KNOWN-ISSUES.md`.

**Done:** Every model of the design loads from the pak, the animated characters animate, and minting twice gives identical bytes.

## Post-implementation code review

**Done:** 24 models (chosen by the user from preview sheets) under `game/assets/models/`; `asset_mint pack-gltf` mints them into one pak, deterministic to the byte; `tests/game` loads every model and checks the clips move; all 24 looked at in `model_viewer`.

**The refused animations:** an engine bug. The clip reducer checked its error only at source keys; a rotation interpolated over a wide arc is exact in the middle and off on both sides, so an evenly swinging limb lost its middle key and the measurement refused the clip (`engine/asset/clip.cpp`, test "a wide symmetric swing"). No limit was changed.

**Decided:** the `open`/`close` node animations of `gate-door` and the crates stay dropped; the game moves doors itself (their colliders move with them anyway).

**For Day 632:** a character has two skins (body `skin0`, head `skin1`) and a clip of each animation for both; play both. Import is unscaled: characters are scaled by 2.4 in the game. Each file has its own copy of its kit's texture in the pak (13 MB in all).

`/code-review high` (2026-12-23), twice (the day's changes, then the clip fix's commit): 9 findings, all fixed: a changed kit texture left a stale pak; `pack-gltf` refused an output with no folder and a `--prefix` with a trailing slash; the character checks could pass with a skin or animation missing; asset files were executable; the minter's and the importer's output versions were not raised for the changed reduction (now 2 and 7, with the recorded fingerprint); the reducer searched for keys it already had; the asset guide described the old reduction. The missing run record is the line below.

**Run (Linux, 2026-12-23):** see the last line in `STATUS.md`'s Day 629 entry; asan `ran 2191 of 4747 tests`, tsan `ran 1854 of 4316 tests`, both clean. `vsebuild test --all` in the plain flavor runs a few `_asan`/`_tsan`-named host tests with whatever those builds last were: rebuild the flavor before believing such a failure. Windows and macOS not run.

