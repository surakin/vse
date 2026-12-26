# Visual scripting project / Day 27 — The Agreement Suite: Every Node

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 26.
**Checkpoint:** C++ target.

Decision 7, proven by tests. A node whose targets cannot be made to agree is not in the catalogue.

## Tasks

- [ ] A harness: a graph is minted as Lua and built as C++; a world runs it on each (interpreter, JIT, C++), and the state hashes are compared after every tick.
- [ ] A graph per built-in node and per binding of the standard set that a graph can call, with inputs that cover the node's edges (zeros, negatives, the ends of the integer range, NaN and infinities where the type allows).
- [ ] World bindings: reads after own writes, spawns and placeholders, destroys, conflicts between partitions, events both ways, waits of each kind, tasks.
- [ ] A test that every catalogue entry has an agreement graph, so a new binding cannot arrive without one.
- [ ] Any difference found is fixed in a back end or a binding, or the node is removed and the removal recorded.

**Done:** Every node in the catalogue has a graph whose Lua and C++ runs give equal hashes, with Clang and with GCC.

## Post-implementation code review

(To be filled in when the day is done.)
