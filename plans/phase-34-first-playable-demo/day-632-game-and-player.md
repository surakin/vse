# Phase 34 / Day 632 — The Game Program and the Player, Top-Down

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 631.

A character you can walk around the level.

## Tasks

- [x] The game derives from `app::Application`, with `sim::Tick` over its systems and `fixed_tick_rate`.
- [x] The player: a physics character, moved by the actions, aiming at the mouse ray on the ground plane.
- [x] A top-down camera that follows, with walls between it and the player handled (fade or hide, decided in the design).
- [x] Character animation from movement (idle, walk, run), blended; fill the engine gap if blending between clips over time is missing.
- [x] Tests: scripted input walks a path and ends at the same place at 1, 4 and 16 threads.

**Done:** The player walks the level from above, and the scripted run is deterministic.

## What was built

- `game/`: `main.cpp` (the program), `game_world` (the station, the player, one tick), `camera` (the top-down view and the point under the pointer). The drawn player is the prefab `game/assets/prefabs/player.prefab.src`; `asset_mint pack-files` mints `.prefab.src` as `/prefabs/<name>`. The mint step moved from the tests to the game's build file.
- The cross-fade between clips was already in the engine; the game starts it on a change of gait (idle, walk, sprint: the kit has no run).
- Walls in front of the player are cut by the camera's near plane, with no engine change.
- Doors are not drawn and do not block until they get their behaviour (Day 638).
- Engine edge found: a character whose capsule touches the floor cannot move along it (`KNOWN-ISSUES.md`).

## Post-implementation code review

`/code-review high`: six findings.

1. **The drawn character trailed its body by a tick** (9 cm when sprinting) and turned a tick late: it was placed after the transform pass. Fixed: the transforms have their own schedule, run after the character is placed. Test added; it failed before the fix.
2. **The camera's near plane also cuts tall things well south of the player.** Not changed: only walls stand there today. In `KNOWN-ISSUES.md` for the enemies day.
3. `game/README.md` named the old mint step. Fixed.
4. `--pak` was a parsed flag, not a setting. Fixed: `game.pak`.
5. Before the pointer had been over the window, the player faced the top-left corner. Fixed: no aim until it has.
6. The game's result lines went through the RHI log channel. Fixed: `out::Print`.

Tests (Linux): `ran 991 of 5736 tests (phases: 3 6 12 22 29 34; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, 1 skipped; asan `ran 884 of 4759`, clean; docs `ran 13`, passed; `game_screenshot` and `game_window` pass, run by name.
