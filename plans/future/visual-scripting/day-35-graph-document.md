# Visual scripting project / Day 35 — The Graph Document

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 34; the editor project's documents and undo (its Day 13) and lossless sources (its Day 42).
**Checkpoint:** Graph editor.

A `.graph.src` open in the editor.

## Tasks

- [ ] A graph document: the model of Day 7 behind the editor's document interface; every change is a command with undo and redo (add, remove, move, connect, disconnect, set a constant, rename, change a variable or a function's signature).
- [ ] Saving writes the fixed-order text; a file changed outside is noticed and handled by the editor's rule.
- [ ] The text editor and the graph editor of one file share the document, as the editor's design says for level sources; what happens while the text does not parse is decided and recorded.
- [ ] Copy and paste of nodes as text in the source format, between graphs.
- [ ] Tests: each command and its undo leave the bytes of the source as before.

**Done:** A graph is changed through commands, undone to its first bytes, and saved.

## Post-implementation code review

(To be filled in when the day is done.)
