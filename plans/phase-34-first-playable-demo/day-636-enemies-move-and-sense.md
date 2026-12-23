# Phase 34 / Day 636 — Enemies I: Moving and Sensing

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 635.

Enemies exist, find their way and notice the player.

## Tasks

- [x] Enemies spawned from the level's places, as navigation agents driving physics characters, animated.
- [x] Senses in Lua: sight (distance, angle, a physics ray), hearing gunshots through events.
- [x] A missing script binding is added to the engine with its thread rule, tests and `script-api.md`, never worked around.
- [x] Tests: an enemy behind a wall does not see; a shot is heard; the world hash is equal at 1 to 16 threads.

**Done:** Enemies patrol and turn toward what they see or hear.

## What was built

- Each of the six standing enemies has a navigation agent (`Controller` drive) on its character body: the crowd says where it wants to go and the character walks there, so walls and other bodies stop it as they do the player. It animates from how far it moved and turns (6 radians a second) to what it attends to, else the way it goes. A dead one loses agent and script.
- `game/assets/scripts/enemy.lua` is minted into the pak (`/scripts/enemy`; `asset_mint pack-files` now takes `.script.src`) and run as each enemy's behaviour. `enemy_<route>_<n>` walks `patrol_<route>_<n>`; one with no points stands.
- Sight: within a range and an angle of where it faces, with a `physics.raycast` against the `wall` layer. Hearing: the game emits `shot` with the place it was fired from; walls do not stop it. What was noticed is attended to for some seconds (it stops and turns to it), then the route goes on. Ranges and times are a table per kind in the script; speeds are in `game_enemies.cpp` until Day 637 makes a type one description.
- The script and the game talk through two components on the body (`actor_components.h`): `game_body` (facing, health; the game writes) and `game_mind` (where to look, aware; the script writes).
- A newly aware enemy calls out (`enemy_alert`).
- **No script binding was missing**: sight, hearing and walking use `component.get`/`set`, `transform.position`, `physics.raycast`, `nav.walk_to`/`stop` and events, so `script-api.md` did not change.
- Two existing checks changed with it: the pak test now mints and finds the script, and the muffling test leaves out the enemies' calls, which are rightly muffled when the caller is behind a wall.

## Post-implementation code review

High effort, five findings, all fixed.

1. **A patrol could stop for good** (important): the script advanced only within 0.8 m of a point, while the crowd can give a point up short of it. It now also advances when the agent has arrived, is blocked or has failed, a second or more after being sent. Test first: a body on the drone's first point held it at 0.82 m.
2. A dead enemy still read as alive and aware to scripts and `EnemyAware`: the lethal hit now writes health 0, clears `aware` and removes `game_mind`. Test first.
3. Routes of more than ten points would have been walked in string order: now ordered by number. No test: the level has no such route.
4. A comment said the enemies had no minds yet.
5. `game_enemies.cpp` was not formatted.

Linux, after the fixes: `ran 777 of 5768 tests (phases: 3 22 34)`, all passed; asan `ran 712 of 4789`, tsan `ran 529 of 4358`, all passed (all three leave display tests out); the game's tests by name, window tests included, `ran 36 of 5768` plain, `ran 32 of 4789` asan, `ran 32 of 4358` tsan, all passed; docs `ran 13 of 5768`, all passed. Both senses tests were seen to fail with the ray, and then the hearing, taken out of the script.
