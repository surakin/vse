# The game

This folder is the engine's game project, by convention: its sources, scripts and assets. Demonstrations of one system are in `demos/`, benchmarks in `benches/`.

Everything in `assets/` is from Kenney's packs (www.kenney.nl); each folder has its `License.txt`.

- `models/`: the level pieces, characters and blasters.
- `audio/`: the sounds and music, each with the `.audio.src` that mints it.
- `textures/`: the particle sprites, the crosshair and the HUD icons. The particle sprites differ from the pack's files: their colour is white and their alpha is the pack's, so that an effect's `colour` tints them and the falloff is applied once.
- `effects/`: the particle effects (`.particles.src`): muzzle flash, impact, sparks, smoke and hit.
- `levels/`: the station: the level, and the navigation source baked from the same boxes.
- `fonts/`: the HUD and menu font, used as the file it is.

All but the font are minted into one pak by `asset_mint pack-files`, today as a step of the game's tests (`tests/game/build.conf`); `vsebuild build game_tests` leaves it in the build tree. A new asset is added to that step's `inputs` and `arguments` (a test mints every file it finds here and fails on a difference).
