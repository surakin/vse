# Phase 32 — First Playable Demo

**Depends on:** Phases 0-30 at minimum (Phase 29: the build tool; Phase 30: pathfinding and navigation, which the game's characters use) (core engine, physics, audio,
scripting), plus Phase 13 (Windows port) since the definition of done below
requires running on Windows too. The editor (Phase 33) follows this phase, so content is
hand-authored via the asset pipeline. Doesn't need Unreal import (Phases 34-35) — this demo is
hand-authored content, not an Unreal-sourced one.
**Goal:** a small real game built with the engine — the first genuine
dogfooding of every system, surfacing real bugs and API ergonomics
problems that no amount of isolated testing would find.
**Definition of done:** a playable (even if tiny/rough) game exists, built
using the engine's own tools/pipeline, running on at least Linux and
Windows.

## Key deliverables (to be expanded into day-by-day tasks when started)

- Game design scope kept deliberately small — this is a dogfooding
  exercise, not a product. Concrete scope (genre, mechanics) to be decided
  when this phase starts, informed by what the engine can actually do at
  that point.
- Fixes/refinements to every touched system, tracked as they're found
  rather than speculated now.

## Notes / open questions

- **Particles (added 2026-12-19):** effects (fire, smoke, sparks, rain, impacts) use `engine/particles` (Phase 31), not a private particle loop; the day files get its entry points when they are written, and `game/particles_demo` is the working example.

- **Navigation (amended on Phase 30 Day 568):** characters and enemies walk with `engine/navigation`, not a private path search: bake the level into a `NAVM` blob with `asset_mint` (`nav` source files, `docs/tutorials/making-a-level-walkable.md`), load it into the world (`NavSystem`, `NavAgent` components or the script bindings), steer a player's character with `NavDrive::Controller` and the physics character, and use the tile cache for doors and crates (`docs/tutorials/doors-and-moving-crates.md`). The day files get these entry points when they are written; `game/navigation_demo` is the working example.

- Full day-by-day breakdown deferred until Phase 27 (and ideally 18) are
  complete.
- This phase is expected to feed back into earlier phases' plans (bug
  fixes, API changes) — that's the point of it existing.
