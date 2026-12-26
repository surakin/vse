# Visual scripting project / Day 28 — The Agreement Suite: Random Graphs and Whole Worlds

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 27.
**Checkpoint:** C++ target.

What single nodes cannot show.

## Tasks

- [ ] A generator of random valid graphs from a seed (chains, branches, loops with bounds, waits, events between entities, variables), with the checker as its oracle of validity; a few hundred seeds in the scoped run, many more under the `soak` label.
- [ ] Worlds of several graphs, mixed (some entities Lua, some C++) in every split, at 1, 2, 3, 7 and 16 threads: one hash.
- [ ] A save made on one target loaded on the other continues to the hash of an uninterrupted run; a replay recorded on one replays on the other.
- [ ] A failing seed is reduced by hand and added as a fixture.
- [ ] The sanitizer flavors of the suite.

**Done:** The random and mixed runs agree in all flavors; the day file quotes the final lines, the `--soak` run included.

## Post-implementation code review

(To be filled in when the day is done.)
