# Phase 32 / Day 600 — The System Tick: One Order

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 599.

One function that advances a world by one tick, used by `Application` and by the C API.

## Tasks

- [ ] Register `engine/simulation` (`engine_c` uses it): `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`.
- [ ] A one-step mode for the physics schedule system, `ParticleSystem::Update` taking nanoseconds, and `SetFixedSteps` on the fixed clock only (the spec's table).
- [ ] The tick in the order of Day 598, parallel inside each step through the job system, with the named points for a program's own systems.
- [ ] Physics runs exactly one `Step` per tick on the fixed clock; scripts and navigation run one step too.
- [ ] `engine_c`'s `frame` calls it; the C tests and pinned hashes do not change.
- [ ] Choosing which worlds tick (an editor keeps an edit world that does not).
- [ ] Tests: equal hashes at 1 to 16 threads and across different frame times.

**Done:** There is one tick order in the tree, the C API uses it, and the pinned hashes are unchanged.

## Post-implementation code review

(To be filled in when the day is done.)
