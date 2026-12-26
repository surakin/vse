# Visual scripting project / Day 29 — Cost, a Real Script and the Checkpoint

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 28.
**Checkpoint:** C++ target.

What the C++ target buys, measured on something real.

## Tasks

- [ ] `script_bench`: the reference graphs as hand-written Lua, generated Lua, generated C++; per update and for 100,000 entities at 1 and 16 threads. The numbers go in the guide; no bound is asserted beyond the bench's regression check.
- [ ] One of the game's Lua behaviors rewritten as a graph (choose a small one with events and a wait); `tests/game` compares the game's state hash with the hand-written script, on both targets. `game/` keeps the hand-written script as what ships unless the user decides otherwise.
- [ ] What the rewrite needed that the language lacked is recorded, and fixed or filed.
- [ ] The user tries it: the demo and the game's behavior on both targets. Notes recorded here; later days adjusted.

**Done:** The costs are recorded, one real behavior runs as a graph on both targets with the game's hash unchanged, and the checkpoint was tried.

## Post-implementation code review

(To be filled in when the day is done.)
