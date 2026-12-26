# Visual scripting project / Day 15 — Graphs Run in a World

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 14.
**Checkpoint:** Lua target.

The proof that the Lua target is an ordinary script.

## Tasks

- [ ] `tests/script_graph`: each reference graph minted at build time (a `[step]` of the test's `build.conf`) and run in a `ScriptRuntime`; expected component values after N ticks.
- [ ] The world hash of a few thousand entities running the mover and the lamp is equal at 1, 2, 3, 7 and 16 threads.
- [ ] Each reference graph beside a hand-written Lua behavior that does the same: equal hashes (the generated Lua is not allowed to differ from what a person would write in its effects).
- [ ] A budgeted world: a graph with an endless loop ends with `BudgetExceeded` and the error names a line the map turns into the loop's node.
- [ ] Saving: a graph's saved variables survive `CapturePersistent` and a load.

**Done:** The tests pass in the plain, asan and tsan flavors; the day file quotes the script's final line.

## Post-implementation code review

(To be filled in when the day is done.)
