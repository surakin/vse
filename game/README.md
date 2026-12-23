# The game

This folder is the engine's game project, by convention: its sources, scripts and assets. Demonstrations of one system are in `demos/`, benchmarks in `benches/`.

The models are in `assets/models/` (Kenney's kits, CC0; each folder has its `License.txt`). They are minted into one pak by `asset_mint pack-gltf`, today as a step of the game's tests (`tests/game/build.conf`); `vsebuild build game_tests` leaves it in the build tree.
