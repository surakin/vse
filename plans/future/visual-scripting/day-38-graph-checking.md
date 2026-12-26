# Visual scripting project / Day 38 — Live Checking and the Generated Code View

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 37; the editor project's text editor (its Days 31 to 35).
**Checkpoint:** Graph editor.

Decision 18, and errors where they are.

## Tasks

- [ ] The checker runs as the document changes, off the frame (a job; the result applied on the main thread) so a large graph does not stall the editor; marks on nodes and pins, a list of messages that jumps to the node.
- [ ] A read-only view of the generated Lua and of the generated C++ for the open graph, in the editor's text widget with its highlighting; selecting a node shows its lines, and a line its node.
- [ ] A graph that does not check shows no stale code as current.

**Done:** An error made in the editor appears on its node within the day's recorded time for a 1,000-node graph, and the code view follows the selection.

## Post-implementation code review

(To be filled in when the day is done.)
