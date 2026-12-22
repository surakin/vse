# Phase 34 / Day 631 — The Level

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 630.

One hand-authored level that can be walked through.

## Tasks

- [ ] The level as `.level.src` files: geometry, static colliders, lights, sky, named places for spawns, pickups and patrol points.
- [ ] The navigation mesh baked from it, with the doors and crates as tile-cache obstacles.
- [ ] Where writing levels by hand hurts, record it as an editor requirement in `plans/phase-35-editor.md`.
- [ ] A free-fly run through it; a test that every named place is on the navigation mesh and reachable.

**Done:** The level loads with `scene::SpawnLevel`, has a navigation mesh, and the reachability test passes.

## Post-implementation code review

(To be filled in when the day is done.)
