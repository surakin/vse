# The game

The engine's game project is in `game/`: a small shooter played on a space station, from above or through the player's eyes, with a switch between the two while playing. It is the first thing built from the engine as a whole, so it is also where to look for how the pieces fit. `game/README.md` says how to play it; this page says how it is put together. The tutorial [A game with two views](../tutorials/a-game-with-two-views.md) builds the smallest version of its shape.

```sh
vsebuild build game        # the program and, beside it in the build tree, game.pak
build/vse-linux/game/game  # --help lists the options, --list-settings the settings
```

## Two halves: the world and the program

| Part | Files | Knows about |
|---|---|---|
| The world | `game_world.*`, `game_level.cpp`, `game_enemies.cpp`, `game_save.cpp`, `combat.*` | the level, the player, the enemies, the rules, one tick; no window, no keyboard, no camera choice |
| The program | `main.cpp`, `view.*`, `camera.*`, `presentation.*`, `game_ui.*`, `save_file.*` | actions, the two views, sound and particles, the menus, the save file |

One structure goes between them each tick: `PlayerControls`, what the player asks for (a direction over the ground, a facing, the trigger, use). The program fills it from the input actions and the view; the world never asks which view made it. What comes back are questions (`PlayerPosition`, `Health`, `Phase`) and a list of `Cue`s: things that happened (a shot, a step, a door) which are only heard and seen and change nothing.

This split is why the game can be tested without a window: `tests/game` drives a `GameWorld` with controls of its own and a null graphics device.

## Two views, one game

`view.*` turns the pointer, the mouse and the move keys into `PlayerControls`, and gives the frame its camera.

- **From above** the player faces the point under the pointer: a ray from the camera onto the plane at the height of the gun. Forward is the way the player faces.
- **First person** the mouse looks (`SetMouseLook`), forward is where the eyes point, and the player's body is hidden while a weapon is held before the camera.

Switching sets a flag and nothing else in the world, so it can happen in the middle of a fight. The sound listener follows the view: the camera in first person, the player's head from above.

## A tick and a frame

The program derives from [`app::Application`](application.md). `OnInput` takes the keys that act once (pause, view, save) and the menus' commands; `OnTick` builds the controls, ticks the world at the fixed rate and hands the cues to sound and particles; `OnRender` blends the last two ticks (`scene::TransformHistory`) and draws. See [Main loop](main-loop.md).

In one tick the world moves the player (a physics character), runs the scripts and the enemies, moves projectiles, doors and crates, steps physics and navigation, and writes the transforms. It gives the same result for the same controls at any thread count.

## Content is data

Everything in `game/assets` is minted into one pak by a step of the build (`game/build.conf`): models, textures, sounds, effects, scripts, prefabs, the level and its navigation mesh. See [Assets](assets.md). The one exception is the font, used as the file it is.

| To change | Edit |
|---|---|
| walls, doors, crates, where things are | `assets/levels/station.level.src`, and `station.nav.src` for what can be walked on |
| what a pickup, an enemy or a weapon is made of | `assets/prefabs/*.prefab.src` |
| how enemies behave | `assets/scripts/enemy.lua` (on `fsm.lua`) |
| the rules: the access code, the alarm, the waves, winning | `assets/scripts/level.lua` |
| an enemy's numbers | `enemy_types.h` |

A new asset file is added to the `inputs` and `arguments` of the pak step; a test mints every file under `assets/` and fails on a difference. `--scripts game/assets/scripts` takes a changed script up while the game runs.

## The engine pieces, and where the game meets them

| Piece | In the game | Guide |
|---|---|---|
| Entities and components | every body, door, crate and pickup; `actor_components.h` is what scripts read and write | [ecs](ecs.md) |
| Physics | the character, walls, crates, the rays of sight and of the rifle | [physics](physics.md) |
| Navigation | enemies' paths; crates that come to rest are cut out of the mesh | [navigation](navigation.md) |
| Scripting | enemy behaviour and level rules | [scripting](scripting.md) |
| Animation | the characters' clips; one joint turned by the host to hold a weapon out | [animation](animation.md) |
| Audio | shots and steps from where they happen, muffled by walls; music | [audio](audio.md) |
| Particles | flashes, impacts, sparks, smoke | [particles](particles.md) |
| UI | the HUD and every menu, over `app::UiLayer` | [ui](ui.md) |
| Settings | the view, the volumes, the mouse, the keys, anti-aliasing | [settings](settings.md) |

## Saving

A save is the level's whole play as bytes (`GameWorld::Save`): bodies, weapons, doors, crates, the rules' state and the scripts' fields. It is read into a world built from the same pak; a damaged, older or foreign file is refused and the world is left as it was. Paths are not saved: enemies work them out again. The file is written on another thread, so the game does not wait for the disk (`save_file.*`).

## Rules that keep it working

1. The world takes controls and gives state; it never reads the keyboard or asks about the view.
2. What is only seen or heard goes through a `Cue`, so it cannot change the outcome.
3. A state that decides the play is in the save and in `StateHash`; the tests compare a loaded world with the one that saved.
4. An entity spawned during a tick is posed before it is drawn.
5. What a player can set is a [setting](settings.md).

## A copy that runs on its own

`scripts/package-game.sh <folder>` (Linux) builds a release game and copies it, the pak, the fonts and the licences. A folder that holds `game.pak` and `fonts/` beside the program is used as a package.
