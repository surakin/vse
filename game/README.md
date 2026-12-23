# The game

`vsebuild build game` builds it: WASD or the arrows move, Shift sprints, V changes between the view from above (the player faces what the pointer is over) and first person (the mouse looks), Escape quits. The left button fires, R reloads, 1 takes the rifle (hits at once) and 2 the repeater (projectiles), once found; ammunition for it and health are picked up by walking over them (`--auto-fire` holds the trigger). Shots, hits, deaths, steps and pickups are heard from where they happen (walls muffle them) and seen as particles; music loops behind. `--sound-volume`, `--music-volume` and `--mute` set how much is heard. `--view first_person` starts in the eyes (the setting `game.view`; `game.mouse_sensitivity` turns the look). `--pak FILE` (the setting `game.pak`) takes another pak.

Enemies walk their routes through the level and go after what they see (in front of them, not through walls) or hear. The guard drone is slow and shoots a ray after a wind-up that can be stepped out of; it keeps coming when hurt. The skitterer is fast and claws. The rogue trooper fires projectiles and takes cover when hurt. Their numbers are in `enemy_types.h`.

`--scripts game/assets/scripts` (the setting `game.scripts`) takes a changed `enemy.lua` or `fsm.lua` up while the game runs.

This folder is the engine's game project, by convention: its sources, scripts and assets. Demonstrations of one system are in `demos/`, benchmarks in `benches/`.

Everything in `assets/` but `scripts/` and `levels/` is from Kenney's packs (www.kenney.nl); each folder has its `License.txt`.

- `scripts/`: what the enemies do (`enemy.lua`, on the state machine of `fsm.lua`; the game's own, not from a pack). The script reads a body's `game_body` component and writes `game_mind` (`actor_components.h`).
- `models/`: the level pieces, characters and blasters.
- `audio/`: the sounds and music, each with the `.audio.src` that mints it.
- `textures/`: the particle sprites, the crosshair and the HUD icons. The particle sprites differ from the pack's files: their colour is white and their alpha is the pack's, so that an effect's `colour` tints them and the falloff is applied once.
- `effects/`: the particle effects (`.particles.src`): muzzle flash, impact, sparks, smoke and hit.
- `prefabs/`: groups of entities the game spawns into the level, such as the player, the enemies, the pickups and the projectile (`.prefab.src`, the level format). The game gives each instance's entities keys of their own, so one prefab can be spawned many times.
- `levels/`: the station: the level, and the navigation source baked from the same boxes.
- `fonts/`: the HUD and menu font, used as the file it is.

All but the font are minted into one pak by `asset_mint pack-files`, a step of the game's build (`game/build.conf`); `vsebuild build game` leaves it in the build tree. A new asset is added to that step's `inputs` and `arguments` (a test mints every file it finds here and fails on a difference).
