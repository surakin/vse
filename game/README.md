# The game

`vsebuild build game` builds it: WASD or the arrows move (forward is the way the player faces: towards the pointer from above), Shift sprints, V changes between the view from above (the player faces what the pointer is over) and first person (the mouse looks), Escape pauses. The left button fires, R reloads, 1 takes the rifle (hits at once) and 2 the repeater (projectiles), once found; ammunition for it and health are picked up by walking over them (`--auto-fire` holds the trigger). Shots, hits, deaths, steps and pickups are heard from where they happen (walls muffle them) and seen as particles; music loops behind. E uses what is in reach. `--sound-volume`, `--music-volume` and `--mute` set how much is heard. `--view first_person` starts in the eyes (the setting `game.view`; `game.mouse_sensitivity` scales the look). `--pak FILE` (the setting `game.pak`) takes another pak.

Enemies walk their routes through the level and go after what they see (in front of them, not through walls) or hear. The guard drone is slow and shoots a ray after a wind-up that can be stepped out of; it keeps coming when hurt. The skitterer is fast and claws. The rogue trooper fires projectiles and takes cover when hurt. The drone and the trooper carry their blasters. Their numbers are in `enemy_types.h`.

The game starts at a title menu (`--skip-title` goes straight into the level). The HUD shows health, the weapon and what to do next, says what E would do, and marks the aim: a reticle under the pointer from above, a crosshair in first person. Escape pauses; winning and losing have their screens. F5 saves and F9 loads while playing (both are also in the pause menu; the title offers Continue and the lost screen the last save when there is one). There is one saved game, in the user's state folder (`--save FILE`, the setting `game.save`, names another); it is written without holding the game up, and a damaged or older one is refused with a message. After a save or a load the enemies work out their ways afresh. For measuring, `--crowd N` adds up to N enemies after a player who cannot be hurt, prints what a frame took at the end, and `--threads N` sets how many threads do the work. F11 while playing (or the settings screen) makes the window fullscreen and back, and the game pauses when its window loses the focus. The menus work by pointer and by keyboard (Tab or the arrows move between the buttons, Enter presses, Escape goes back; on the settings screen Tab and Shift+Tab move between the controls and the arrows change the one that has the focus). Settings (view, mouse, volumes, anti-aliasing, keys) are kept in the user's settings file.

The level: doors open to whoever comes near, and crates can be shoved about (enemies walk around where they come to rest). Take the access code from the terminal in Storage (E): the alarm sounds, the hub wakes and the reactor's door unlocks. Press E at the console in the reactor room, hold out for 30 seconds against three waves, and the level is won; without health it is lost. The rules are `scripts/level.lua`.

`--scripts game/assets/scripts` (the setting `game.scripts`) takes a changed `enemy.lua`, `fsm.lua` or `level.lua` up while the game runs.

This folder is the engine's game project, by convention: its sources, scripts and assets. Demonstrations of one system are in `demos/`, benchmarks in `benches/`.

Everything in `assets/` but `scripts/` and `levels/` is from Kenney's packs (www.kenney.nl); each folder has its `License.txt`.

- `scripts/`: what the enemies do (`enemy.lua`, on the state machine of `fsm.lua`) and the rules of the level (`level.lua`, which writes `game_rules`); the game's own, not from a pack. The script reads a body's `game_body` component and writes `game_mind` (`actor_components.h`).
- `models/`: the level pieces, characters and blasters.
- `audio/`: the sounds and music, each with the `.audio.src` that mints it.
- `textures/`: the particle sprites, the crosshair and the HUD icons. The particle sprites differ from the pack's files: their colour is white and their alpha is the pack's, so that an effect's `colour` tints them and the falloff is applied once.
- `effects/`: the particle effects (`.particles.src`): muzzle flash, impact, sparks, smoke and hit.
- `prefabs/`: groups of entities the game spawns into the level, such as the player, the enemies, the pickups and the projectile (`.prefab.src`, the level format). The game gives each instance's entities keys of their own, so one prefab can be spawned many times.
- `levels/`: the station: the level, and the navigation source baked from the same boxes.
- `fonts/`: the HUD and menu font, used as the file it is.

All but the font are minted into one pak by `asset_mint pack-files`, a step of the game's build (`game/build.conf`); `vsebuild build game` leaves it in the build tree. A new asset is added to that step's `inputs` and `arguments` (a test mints every file it finds here and fails on a difference).

## A copy that runs on its own

`scripts/package-game.sh <folder>` builds the game in `build/vse-linux-release` and copies it, its pak, its fonts and the licences into the folder (Linux). A folder that holds `game.pak` and `fonts/` beside the program is used as
a package: nothing is read from the source or build tree.
