# Visual scripting project / Day 6 — The Node Catalogue

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Days 2, 4 and 5.
**Checkpoint:** Language and checker.

Every node a graph can hold, from what the engine declares.

## Tasks

- [ ] `script_graph::Catalogue`, built from the binding registry (a node per binding: pins from the signature, the parameter names and the descriptions; the thread rule gives the kind: `Pure` and `WorldRead` data nodes, `WorldWrite` execution nodes, `MainThreadOnly` left out), the component catalogue (a get and a set node per component, a pin per field) and the declared events (an emit node and a handler node each).
- [ ] The built-in nodes: event entries for the lifecycle callbacks; branch, sequence, switch, for, for-each, while; variable get and set; constants; conversions; the latent nodes (`wait`, `wait_frames`, `wait_event`, `wait_task`, `after`, `every`, `tween`); function call and return; the request-and-reply pair (decision 11).
- [ ] A node type has a stable id (a binding's id, a component's id and field names, an event's name) and a version of its pins, so a graph can say which node it meant when the engine has changed.
- [ ] Lua's operators are **not** nodes of their own beyond `+ - * /` and comparisons: modulo, power and math are the bindings of Day 2. A test fails if a catalogue entry would be emitted as `^`, `%` or `math.*`.
- [ ] A generated reference page of the nodes (as `script-api.md` is generated), kept current by a test.

**Done:** The catalogue of the engine's standard bindings and components is built, dumped in a fixed order with the same bytes on every run, and documented.

## Post-implementation code review

(To be filled in when the day is done.)
