# Visual scripting project / Day 10 — Lowering to the Structured Form

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 9.
**Checkpoint:** Language and checker.

Both back ends start from one small form, so neither reads the graph and neither can choose an order.

## Tasks

- [ ] The form: per event and per function, a tree of statements (call, set, branch, loop, wait point, return) over expressions.
- [ ] The order of evaluation is fixed here: an execution node's data inputs in pin order, depth first, each data node once per execution node that needs it; a data node with two users under one execution node is evaluated once and held in a temporary.
- [ ] Every statement and temporary keeps the node id and pin it came from (the line map and the wire values need it).
- [ ] The request-and-reply pair, `after`, `every` and `tween` are expanded here or left to the back ends: decide by which keeps the two targets closest, and record it.
- [ ] A text dump of the form, committed for the reference graphs; a test that two graphs differing only in positions and comments lower to the same form.

**Done:** The reference graphs lower to committed dumps, byte for byte the same on every run.

## Post-implementation code review

(To be filled in when the day is done.)
