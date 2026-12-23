# Phase 34 / Day 638 — Doors, Crates and the Rules of the Level

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 637.

The level reacts, and the game can be won and lost.

## Tasks

- [x] Doors that open (navigation links or obstacles updated), crates that can be pushed or broken (tile cache).
- [x] Level rules in Lua: triggers, the objective, winning and losing, restart without restarting the program.
- [x] Tests: enemies path through an opened door and around a moved crate; restart gives the same world as a fresh start.

**Done:** The level can be played from start to win or loss and played again.

## What was built

- `game/game_level.cpp`: the four doors (the leaf sinks into the floor for whoever comes near; a shut door stops bodies; the reactor's is locked and cuts the navigation mesh until the access code is taken), the ten crates (pushable bodies of 30 kg, the model and a navigation obstacle following), and what the rules say: the hub wakes, three waves come.
- A navigation tile cache in the game, built at load from the level's still boxes.
- `assets/scripts/level.lua`: explore, alarm, holdout (30 s), won or lost; it writes the new `game_rules` component. `enemy.lua` answers the alarm.
- The access code is taken from a computer terminal (Kenney Space Station Kit; the user chose the model and pushable crates).
- E uses, Enter plays again (the world and its presentation are remade), the door, alarm and reactor sounds and the alarm music.

Found on the way: `nav::NavSystem` cut a box obstacle's footprint a quarter turn off (it passed the entity's +Z as the box's x axis). Fixed with a test in `tests/navigation`. An offscreen run with restarts showed that the second level could not be set up (the mixer refused its buses); fixed with a test.

## Post-implementation code review

`/code-review high`: seven findings, all fixed. The behaviour ones got a test that failed first.

1. Rebuilt navigation tiles used a slanted box's bounds, losing floor in room corners: the corners are now turned with the box.
2. An arriving enemy could appear inside the player or another enemy: it arrives at the nearest free place beside its mark.
3. One who fell on the tick the reactor ran had won: the game turns that into a loss.
4. A wave ignored a player more than 45 m away, so the holdout could be waited out: one that hunts has no limit.
5. A restart kept the old picture in the temporal history: it is cut.
6. An unused parameter was silenced with a cast: removed.
7. `STATUS.md` had no entry: added.

**Found by the user playing it:** the terminal holding the access code was walked over and vanished. It now stays, and the code is taken with E.

The user also took that terminal for the reactor: nothing was drawn where it is started. A solid console stands there now (Space Station Kit `computer-system`, chosen by the user) and the status line says where it is. With it: affected `ran 518 of 5795 tests (phases: 3 30 34)`, asan `ran 500 of 4816`, tsan `ran 323 of 4385`; the game by name `ran 72 of 5795`, asan `ran 68 of 4816`, tsan `ran 68 of 4385`; docs `ran 13 of 5795`; all passed.

Linux: affected `ran 517 of 5794 tests (phases: 3 30 34)`, asan `ran 499 of 4815`, tsan `ran 322 of 4384`; the game by name `ran 61 of 5794`, asan `ran 57 of 4815`, tsan `ran 57 of 4384`; docs `ran 13 of 5794`; all passed. Windows and macOS not run.
