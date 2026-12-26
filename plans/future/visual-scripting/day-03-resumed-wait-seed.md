# Visual scripting project / Day 3 — Engine: Resumed Waits Seeded by the Runtime

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 1.
**Checkpoint:** Language and checker.

Spike 2: the random stream after a wait depends on the backend's coroutine id, which in LuaJIT counts every call into the partition's state. A C++ behavior cannot reproduce it.

## Tasks

- [ ] `ScriptRuntime` seeds a resumed wait from a count it owns (the instance's own count of waits, as in the spike's patch, or better if the day finds one), for timers, event waits and task waits.
- [ ] A test: two worlds that differ only in an unrelated behavior making extra calls in the same partitions draw the same numbers after a wait (it fails before the change).
- [ ] The committed hashes that change are found and updated, each named in the day file with why it changed; the replay and persistence tests still pass.
- [ ] The count is saved where a save needs it, or the day records that a restored session starts its counts afresh (waiting coroutines are not saved today).
- [ ] `KNOWN-ISSUES.md`: item (2) of the 2026-12-26 scripting entry removed. Item (1), `x ^ 2` under the interpreter and the JIT: the guide's sentence is corrected to what is true, a test pins the difference so a LuaJIT update that changes it is noticed, and the entry is removed or kept with what remains.

**Done:** The stream of a resumed wait depends on the world seed, the entity, the tick and the instance's own history only; the scripting tests pass in all flavors.

## Post-implementation code review

(To be filled in when the day is done.)
