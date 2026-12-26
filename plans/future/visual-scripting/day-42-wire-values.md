# Visual scripting project / Day 42 — Values on Wires and the Checkpoint

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 41.
**Checkpoint:** Debugging.

Decision 19: while stopped, a wire shows what it carries.

## Tasks

- [ ] The development form of the Lua (Day 17) keeps each data node's result in a named local; the line map says which local is which pin. At a stop the editor reads the locals of the frame and shows the values on the wires and pins of nodes already evaluated in this execution.
- [ ] A value not yet computed, or out of scope, shows as such, never a stale one.
- [ ] Large values (arrays, maps, text) are shortened on the wire and shown whole in a panel.
- [ ] The cost of the development form against the release form, measured and recorded.
- [ ] The user tries it. Notes recorded here.

**Done:** Stopped at a node of the mover graph, the wires into it show the values the next step will use; the checkpoint was tried.

## Post-implementation code review

(To be filled in when the day is done.)
