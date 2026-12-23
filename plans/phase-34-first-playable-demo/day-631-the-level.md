# Phase 34 / Day 631 — The Level

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 630.

One hand-authored level that can be walked through.

## Tasks

- [x] The level as `.level.src` files: geometry, static colliders, lights, sky, named places for spawns, pickups and patrol points.
- [x] The navigation mesh baked from it, with the doors and crates as tile-cache obstacles. (Authored as `nav_obstacle`s and left out of the bake; the `TileCache` that cuts them at run time comes with the doors, Day 638.)
- [x] Where writing levels by hand hurts, record it as an editor requirement in `plans/phase-35-editor.md`.
- [ ] A free-fly run through it (not done: nobody has flown it; moved to Day 632's first run); [x] a test that every named place is on the navigation mesh and reachable.

**Done:** The level loads with `scene::SpawnLevel`, has a navigation mesh, and the reachability test passes.

`game/assets/levels/station.level.src` and `station.nav.src`, minted by `pack-files` into the game's pak. Five rooms from the room pieces (their four openings each closed by a door's corridor or an end piece), four doors, ten crates, two pillars, 15 lights, 28 named places; no sky, the station is indoors. Doors and crates carry `nav_obstacle` and stay out of the bake. The navigation mesh is a resource of its own (`/navigation/station`); the level does not reference it. The look was checked from four offscreen views with `model_viewer --level`; nobody has flown through it in a window. Tests: `tests/game/game_level_test.cpp`.

## Post-implementation code review

`/code-review high` (2026-12-23): eight findings, all fixed: the C API could not spawn a level with a `nav_obstacle` (test added); `pack-files` minted an including level before the included one when listed first; crate colliders were three times as high as the crates; flying a level moved at the level's radius a second; the overlay said 0 meshes for a pak; the collider test checked one direction only; `STATUS.md` and the task boxes.

Afterwards the user had the crates scaled to 2.4, the characters' factor (about 0.84 m high); three moved so that none overlaps another or a named place. Reviewed: one finding (nothing tied a crate's collider to its drawn size), fixed with a test.
