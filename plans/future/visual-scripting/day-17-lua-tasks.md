# Visual scripting project / Day 17 — Task Functions, Named Temporaries and the Checkpoint

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 16.
**Checkpoint:** Lua target.

The rest of the Lua target, and something to try.

## Tasks

- [ ] Task functions: emitted as source text handed to `task.run`, `task.map` and `task.parallel_for`, with `wait_task`; results equal at 1, 2, 7 and 16 threads and 1, 3 and 16 task states.
- [ ] A development form of the Lua (decision 19 needs it): every data node's result in a named local the line map names, kept alive to the end of its execution node; the release form may fold them. Both forms give the same world hash, tested.
- [ ] `demos/`: a small graph demo, or the script demo with one behavior replaced by a graph (decide; `game/` stays hand-written until Day 29).
- [ ] The user tries it: a graph written as text, minted, run, changed, reloaded. Notes recorded here and later days adjusted.

**Done:** Task functions run from graphs, both Lua forms agree, and the checkpoint was tried.

## Post-implementation code review

(To be filled in when the day is done.)
