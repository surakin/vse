# Visual scripting project / Day 33 — The Node Canvas: Interaction

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 32.
**Checkpoint:** Graph editor.

Selecting, moving and wiring.

## Tasks

- [ ] Hit testing of nodes, pins and wires at any zoom; hover.
- [ ] Selection: click, add to selection, a rectangle; moving the selection with snapping to a grid; the canvas reports intended changes to its owner ("move these", "connect these pins", "delete") and changes nothing itself, so the owner can make them undoable commands.
- [ ] Wires: drag from a pin, the owner says which pins may take it (highlighted), drop on a pin or on empty space (the owner may open a palette there).
- [ ] Keyboard: delete, select all, copy and paste through the owner, arrow-key nudging; focus and the editor's window manager.
- [ ] Scrolling at the edges while dragging; behaviour at a small widget size (the editor's panels are resizable).

**Done:** Every interaction is covered by a harness test that checks the request the owner received.

## Post-implementation code review

(To be filled in when the day is done.)
