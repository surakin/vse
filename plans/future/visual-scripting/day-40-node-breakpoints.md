# Visual scripting project / Day 40 — Breakpoints on Nodes

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 39.
**Checkpoint:** Debugging.

The existing script debugger, seen as a graph. Lua target only (decision 6).

## Tasks

- [ ] A breakpoint on a node is a breakpoint on its line (the line map) through `ScriptDebugger` and the in-process transport; set and cleared from the canvas, kept with the editor's state, not in the graph source.
- [ ] A stop highlights the node in its graph (opening it if needed) and shows which entity and partition stopped; continue and detach.
- [ ] With `script.debug_pause_all` the world is held as today; the editor stays responsive.
- [ ] A graph built as C++ cannot be stopped: the applet says so and offers to run it as Lua.

**Done:** A breakpoint set on a node of a running graph stops there, and continuing resumes the world.

## Post-implementation code review

(To be filled in when the day is done.)
