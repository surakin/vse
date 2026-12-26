# Visual scripting project / Day 9 — The Checker: Execution and the Model's Rules

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 8.
**Checkpoint:** Language and checker.

The rules that come from the scripting model. A refused graph is told which rule, in the words of `docs/guide/scripting-and-threads.md`.

## Tasks

- [ ] Event chains: one entry each, no chain reachable from two entries except through a function; `on_destroy` and `on_disable` chains hold no latent node (a wait there is dropped by the runtime).
- [ ] Latent nodes only in event chains and in functions marked latent; a latent function is called from an execution chain only.
- [ ] Task functions hold `Pure` nodes only and no variable of the instance; what crosses is within the `Value` limits.
- [ ] Functions: inputs and outputs typed, no recursion unless the day decides to allow it (record the decision and why), libraries resolved with no cycle between them.
- [ ] Loops: a `while` and a `for` are legal as they are; the instruction budget ends a runaway one on the Lua target and nothing does on the C++ target (decision 6). The checker warns for a loop with no exit it can see.
- [ ] A spawned entity's placeholder handle stored in a variable across a wait is reported (the handle names another tick's spawn).

**Done:** Each rule has a failing fixture; the messages name the rule and the node.

## Post-implementation code review

(To be filled in when the day is done.)
