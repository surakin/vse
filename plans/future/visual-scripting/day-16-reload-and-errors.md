# Visual scripting project / Day 16 — Reload and Errors by Node

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 15.
**Checkpoint:** Lua target.

Working on a graph while the world runs.

## Tasks

- [ ] A changed graph source is minted again and reloaded through `ScriptReloader` with `script.hot_reload` on (the dev-out file and `ScriptDevWatcher`): instances keep their variables; a graph that no longer checks leaves the old version running and reports.
- [ ] A variable added, removed or retyped across a reload: what the instance holds afterwards is decided, recorded and tested.
- [ ] `script_graph::NodeOfLine(map, script, line)` and a helper that rewrites a script error (`chunk:line: text`) into one that names the node; used by the tests now and by the editor later.
- [ ] The request-and-reply pair and `tween` on a running world, across a reload.

**Done:** A graph edited as text while a test world runs is picked up between ticks, and a run-time error is reported with its node.

## Post-implementation code review

(To be filled in when the day is done.)
