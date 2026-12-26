# Visual scripting project / Day 8 — The Checker: Types and Wires

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 7.
**Checkpoint:** Language and checker.

What makes a graph well formed before anything is generated.

## Tasks

- [ ] Every node type exists in the catalogue at the version the graph names; a changed or removed one is reported with what changed.
- [ ] Wires join equal types only (decision 10); a conversion is a node from the catalogue's list. A helper offers the conversion node for a pair of types, for the editor to insert and for messages ("needs an integer-to-float node").
- [ ] Required pins are connected or hold a constant; a constant fits its type and the `Value` limits.
- [ ] Data wires have no cycle; an execution output has at most one wire, an execution input any number.
- [ ] Every message names the node id and the pin, and has a stable code that tests and the editor use; the messages are listed in the guide page.

**Done:** Each rule has a failing fixture with the expected code and node, and the three reference graphs pass.

## Post-implementation code review

(To be filled in when the day is done.)
