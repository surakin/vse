# Phase 34 / Day 630 — Assets: Sounds, Music, Fonts and Effects

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 629.

Everything that is not a model.

## Tasks

- [x] Gunfire, impacts, footsteps, doors, pickups, voices of enemies and music minted as audio clips.
- [x] The HUD's font and icons.
- [x] Particle effects written for muzzle flash, impact, sparks, smoke and hit.
- [x] The minting time of a clean and an unchanged build is recorded.

**Done:** The whole asset set mints as one build step of the project.

The files were chosen by the user from a page of players and previews (2026-12-23): 15 sounds and pieces of music, 15 particle textures, a crosshair, seven icons and Kenney Future. `asset_mint pack-gltf` became `pack-files`, which also takes PNGs, `.audio.src` and `.particles.src`; the game_pak step mints the models, textures, sounds and effects into one pak. The font is not minted: the text layer reads the TTF file.

Minting time (Linux, 32 threads, `linux` configuration): `vsebuild build game_tests` with the pak removed 12.3 s (the mint alone 11.5 s), unchanged 0.3 s.

## Post-implementation code review

`/code-review high` (2026-12-23): five findings, all nits, all fixed: `pack-files` now says which step failed and why (and the line of a bad source) and names the resource and id behind a missing dependency; the particle sprites' colour, which repeated their alpha and would have darkened the effects, is now white; the re-mint test also collects `.gltf` files; `STATUS.md` updated.
