# Visual scripting project / Day 19 — Engine: Native Waits

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 18.
**Checkpoint:** Native behaviors.

A chain that waits is a C++20 coroutine in the partition's wait list.

## Tasks

- [ ] The chain type over `jobs/coroutine.h`: awaiters for seconds, frames, an event and a task; its frame allocated from the partition (a promise `operator new` that uses the partition's allocator), counted against `coroutine_limit`.
- [ ] The runtime resumes native and Lua waiters from one list in the one order `(wake time, entity id, creation order)`, with the seed of Day 3.
- [ ] Cancel rules equal to Lua's: destroying the entity or removing the component drops the frames without another step; a disabled instance's timers stand still; `on_destroy` and `on_disable` may not wait.
- [ ] A wait while the limit is reached fails the instance by the `script.on_error` policy, as for Lua.
- [ ] Tests: the latent tests' cases (`latent_test.cpp`) run for a native behavior; no frame is leaked (the sanitizer flavors) when a world with waiting coroutines is destroyed.

**Done:** The lamp behavior written by hand in C++ equals its Lua form, with a random draw after each wait, at every thread count, alone and mixed.

## Post-implementation code review

(To be filled in when the day is done.)
