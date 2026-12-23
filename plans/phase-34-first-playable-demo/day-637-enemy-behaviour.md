# Phase 34 / Day 637 — Enemies II: Behaviour

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 636.

Three enemy types that play differently.

## Tasks

- [x] A small state machine or behaviour tree as a Lua library in the game: patrol, notice, chase, attack, take cover or retreat.
- [x] Three types that differ in speed, health, weapon and behaviour, described as data.
- [x] Script hot reload works on a running game.
- [x] Tests: each state is reached in a scripted scenario; determinism across thread counts.

**Done:** A fight with all three types plays out and each behaves as designed.

## What was built

- `game/assets/scripts/fsm.lua`: a small state machine (a state returns the next one's name), minted as a module `enemy.lua` requires. States: patrol, notice (a moment before it acts), chase (to where it last saw or heard the player), attack, cover.
- `game/enemy_types.h`: each type as one description (health, speed, sight, field of view, hearing, memory, reaction, attack, range, wind-up, cooldown, damage, what it does when hurt); the script is given it as a parameter.
- Drone: a ray at where the player was when the 0.8 s wind-up began (it can be stepped out of), 15 damage, keeps coming when hurt. Skitterer: rushes, claws for 10. Trooper: projectiles at 14 m/s for 8, and when hurt goes where the walls hide it (within 5 m), else backs off.
- The script asks for attacks by counting them in `game_mind`; the game makes them (`GameWorld::Attack`). Enemy projectiles use the pool the player's do (64 now), hurt only the player, and ignore their shooter.
- Cues for the wind-up (sparks), the enemy's shot (sound, flash) and the player being hit.
- Hot reload: `--scripts game/assets/scripts` (the setting `game.scripts`) reads `enemy.lua` and `fsm.lua` twice a second and takes a change up through `ScriptReloader`. Off unless asked for, since it is outside the deterministic run.
- Changed with it: the earshot test kills the enemies first, since being shot back at is heard wherever the ears are.

## Post-implementation code review

High effort, nine findings, all fixed.

1. Reload did not change what living enemies did about shots and hits (the handlers kept the old code): they now only note the event, and `on_update` acts on it. Test first.
2. A script that did not compile was reported with no reason: each problem is printed with its module, and kept in `GameWorld::ScriptProblem`. Test first.
3. A good change beside a broken one was lost: a module counts as taken up only when it was applied. Test first.
4. Reload refused what the minter accepts (BOM, CR, `require("fsm")`): handled. Test first. A `require` with a space before its parenthesis is still not rewritten.
5. A hurt trooper could pick a place beyond a wall: it must now have a whole path of at most 9 m, and it walks to the mesh point. Fixing it showed that no place was ever found (the mesh was asked for at a body's centre, 0.9 m over the floor); the cover test had caught that before the review. No test for the far side of a wall: the level has no such spot within reach.
6. A return to patrol could skip a point on the old chase goal's state: the goal is forgotten on entering patrol. No test of its own.
7. The first poll reloaded unchanged scripts: the text at `WatchScripts` is the baseline. Test first.
8. A dead enemy kept its last state: it is `Patrol`. Test first.
9. A stale comment on `Cast`.

Linux, after the fixes: `ran 56 of 5778 tests (phases: 34)`, all passed; asan `ran 52 of 4799`, tsan `ran 52 of 4368`, all passed (these leave display tests out); the game's tests by name, window tests included, `ran 46 of 5778` plain, `ran 42 of 4799` asan, `ran 42 of 4368` tsan, all passed; docs `ran 13 of 5778`, all passed. No engine file changed.
