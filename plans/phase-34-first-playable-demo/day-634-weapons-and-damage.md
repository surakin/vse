# Phase 34 / Day 634 — Weapons, Health and Pickups

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 633.

Shooting works and hurts.

## Tasks

- [x] Two weapons (one hitscan by a physics ray, one with projectiles), ammunition, reload, one `fire` action in both views.
- [x] Health, damage, death, and pickups for health and ammunition.
- [x] Hit results reach scripts as events.
- [x] Tests: hits, misses, cover blocks a shot, a projectile does not tunnel through a wall, ammunition runs out.

**Done:** Both weapons work in both views against targets.

## What was built

`game/combat.{h,cpp}` holds the weapons' rules (rifle: 34 damage, three a second, magazine 12, endless reserve; repeater: 12 damage, about eight a second, magazine 30, at most 120 carried, projectiles at 18 m/s swept by a ray each tick). `GameWorld` has six standing enemies (the level's `enemy_hub_*`, `enemy_storage_1`, `enemy_control_1`, `enemy_reactor_*`; drone, skitterer, trooper), health and death, the pickups and a pool of 32 projectiles, and sends `hit`, `killed` and `pickup` to the script bus. Assets chosen by the user: the Platformer Kit's heart, the Blaster Kit's large clip and tipped foam bullet; robot, alien and soldier as the three enemies.

The spawner refuses a second instance of a level (its entities have fixed keys), so the game gives each instance keys of its own with `storage::KeyIndex::Assign`.

A status line (health, ammunition) is on screen until the HUD of Day 639; `--auto-fire` holds the trigger. The damage the player takes is only dealt by tests until the enemies act (Days 636-637).

## Post-implementation code review

`/code-review high`: five findings, all nits, all fixed. The pickup colour map was missing from the pak step's inputs; `PlacePlayer` left the drawn body behind until the next tick; `StateHash` left out the weapon in hand, the timers and the projectiles' motion; `Give` could pass the most ammunition carried; an empty magazine reloaded only while the trigger was held. The last four have tests that were seen to fail first (the cap's ran after its fix).

Linux, `--affected`: `ran 33 of 5754 tests (phases: 34; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, all passed; asan `ran 29 of 4775 tests (...)`, all passed; `--all -L docs` 13 of 13. Windows and macOS not run.
