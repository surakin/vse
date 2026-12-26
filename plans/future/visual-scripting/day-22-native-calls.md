# Visual scripting project / Day 22 — Engine: Calling Bindings from C++

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 21.
**Checkpoint:** Native behaviors.

Spike 2: the binding functions are in anonymous namespaces. Generated code needs a way in.

## Tasks

- [ ] A first version through the registry: a typed call helper that packs arguments into `Value`s, invokes by binding id and unpacks, with the entity check of an installed state (the spike measured 0.3 to 0.65 µs more per two calls than direct calls).
- [ ] Direct calls where they pay: the day lists the bindings the reference graphs spend their time in, declares those functions in headers generated code may include, and measures again. A rule for which bindings get a declaration is recorded.
- [ ] A typed component path: read a stored component as its struct with the overlay applied, write it as a command, without a `Value` map (the map was most of the C++ target's remaining cost in the spike). Same values, order and conflicts as `component.get` and `component.set`, tested against them.
- [ ] `script_bench` gains the native cases; the numbers go in the guide's "Cost".

**Done:** A hand-written C++ behavior calls any standard binding and reads and writes components, with hashes equal to the Lua form and the cost recorded.

## Post-implementation code review

(To be filled in when the day is done.)
