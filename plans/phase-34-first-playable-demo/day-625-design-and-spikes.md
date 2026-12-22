# Phase 34 / Day 625 — Game Design, Spikes and Phase Setup

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Phase 33.

Settle what the game is and find the largest risk before building on it.

## Tasks

- [ ] `CURRENT_PHASE` is 34, `scripts/test-phase.sh --start-day` recorded; `tests/phases.txt` and `tests/module_map.txt` lines for what the phase adds.
- [ ] The game design in `docs/superpowers/specs/YYYY-MM-DD-first-demo-design.md`: the level (a sketch of its rooms, doors and cover), the two weapons, the three enemy types and their behaviours, the controls of both views, winning and losing, and the game's name.
- [ ] The list of Kenney packs and the files wanted from each, with their licence; the user fetches them (the agent downloads nothing unasked). Only the files the game uses are committed, and their size is recorded.
- [ ] Spike: import one character, one prop and one level piece from the fetched packs with `asset_mint import-gltf`; record what is not read (animation, materials, shared textures) as tasks of Day 629.

**Done:** The spec is committed and approved by the user, the import spike is answered in it, and the pack list is with the user.

## Post-implementation code review

(To be filled in when the day is done.)
