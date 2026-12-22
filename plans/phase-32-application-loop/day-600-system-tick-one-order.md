# Phase 32 / Day 600 — The System Tick: One Order

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 599.

One function that advances a world by one tick, used by `Application` and by the C API.

## Tasks

- [x] Register `engine/simulation` (`engine_c` uses it): `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`.
- [x] A one-step mode for the physics schedule system, `ParticleSystem::Update` taking nanoseconds, and `SetFixedSteps` on the fixed clock only (the spec's table).
- [x] The tick in the order of Day 598, parallel inside each step through the job system, with the named points for a program's own systems.
- [x] Physics runs exactly one `Step` per tick on the fixed clock; scripts and navigation run one step too.
- [x] `engine_c`'s `frame` calls it; the C tests and pinned hashes do not change.
- [x] Choosing which worlds tick (an editor keeps an edit world that does not).
- [x] Tests: equal hashes at 1 to 16 threads and across different frame times.

**Done:** There is one tick order in the tree, the C API uses it, and the pinned hashes are unchanged.

## Post-implementation code review

`/code-review high` over the day's work: 5 findings (2 important, 3 nits), all fixed.

1. `SystemStages` passed no character set to the physics events, so scripts never heard a character's contacts. Fixed; test seen failing.
2. The C API's `frame` placed joint attachments twice a world (the old `AttachWorld` call was left beside the new `End` stage). Removed; no test sees it (attaching twice gives the same result except for chains).
3. A fixed tick that is not 1/N seconds stepped physics by another length, silently. It now aborts, and the header says the stages set `step_hz`.
4. `StepMode::OnePerRun` blended with alpha 1, moving the last bits. At alpha 1 the body's pose is copied; test seen failing.
5. `tests/simulation/build.conf` did not say why the layout was left.

"Choosing which worlds tick" is the shape of `sim::Tick`: it runs the one world it is given, and a program calls it for the worlds that run (`docs/guide/main-loop.md`).

The C API's `frame` implements `sim::TickStages` over its own world object (`CWorldStages`), with the variable frame time (`fixed` false), so its behaviour and pinned hashes are unchanged.

**Runs** (Linux): `scripts/test-phase.sh --affected --flavor all`, `ran 2686 of 14564 tests (phases: 3 6 12 23 25 29 31 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, 2650 passed, 36 skipped. Not the full suite. `build/vse-gcc-nounity` builds.
