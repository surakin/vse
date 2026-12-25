# Phase 35 / Day 657 — Documents, Commands and Undo

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 656.
**Checkpoint:** Shell.

Every change goes through one stack.

## Tasks

- [ ] `editor_api`: `Document`, `Command`, a stack per document with undo, redo and a saved mark.
- [ ] Commands that merge (a drag is one step); a failed command changes nothing.
- [ ] Save, save all, and the unsaved prompt on close and quit.

**Done:** Tests undo and redo long sequences back to the same bytes.

## Post-implementation code review

(To be filled in when the day is done.)
