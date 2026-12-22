# Phase 34 / Day 632 — The Game Program and the Player, Top-Down

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 631.

A character you can walk around the level.

## Tasks

- [ ] The game derives from `app::Application`, with `sim::Tick` over its systems and `fixed_tick_rate`.
- [ ] The player: a physics character, moved by the actions, aiming at the mouse ray on the ground plane.
- [ ] A top-down camera that follows, with walls between it and the player handled (fade or hide, decided in the design).
- [ ] Character animation from movement (idle, walk, run), blended; fill the engine gap if blending between clips over time is missing.
- [ ] Tests: scripted input walks a path and ends at the same place at 1, 4 and 16 threads.

**Done:** The player walks the level from above, and the scripted run is deterministic.

## Post-implementation code review

(To be filled in when the day is done.)
