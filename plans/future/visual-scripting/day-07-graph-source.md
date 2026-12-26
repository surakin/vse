# Visual scripting project / Day 7 — The Graph Model and Its Source Format

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 6.
**Checkpoint:** Language and checker.

Decision 8: a graph is a text source, `.graph.src`, with positions and comments in the same file.

## Tasks

- [ ] The model: a behavior graph (decision 4) with its variables (type, default, saved, exposed as a parameter), event chains, functions; and a function library graph. Nodes with stable ids, node type references, constants on unconnected pins, execution and data wires, positions, comments and groups.
- [ ] The source format, written down in the guide page: readable, one node and one wire per line or block, in a fixed order so that the same graph gives the same bytes and unrelated edits do not touch the same lines.
- [ ] Reader and writer: read, write, read again gives the same model and the same bytes; unknown keys are kept or refused (decide, record).
- [ ] Hostile input: limits on size, nodes, wires, nesting and text lengths; every failure by value with a line; a fuzz of the reader (any bytes, no crash, no unbounded memory).
- [ ] Three reference graphs written by hand and committed as fixtures: a mover (reads, writes, random), a lamp (a wait in a loop), a door (events, a variable, a function).

**Done:** The reference graphs load and save without a byte of difference, and the fuzz runs clean in the sanitizer flavors.

## Post-implementation code review

(To be filled in when the day is done.)
