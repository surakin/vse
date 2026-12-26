# Visual scripting project / Day 20 — Engine: Native Events and the Host's Helpers

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 19.
**Checkpoint:** Native behaviors.

What the Lua behavior host gives a script, for C++.

## Tasks

- [ ] Subscribing from a native instance (`on`, `once`, `off`), handlers called as `(self, payload, sender)` in the bus's order among Lua subscribers of the same partition; `emit` and `emit_to` as the bindings do.
- [ ] `wait_event` for a native chain, including the rule that a handler waiting for its own event waits for the next one.
- [ ] `spawn`, `stop`, `after`, `every` and `tween` for native chains with Lua's timing (one tick for a spawn, the last `tween` call exactly at the end value).
- [ ] The event tests' cases (`event_test.cpp`) run for native behaviors and for a mix: latency of one tick, chain limit, cleanup on destroy.

**Done:** The door behavior written by hand in C++ equals its Lua form in a world where the two kinds send each other events.

## Post-implementation code review

(To be filled in when the day is done.)
