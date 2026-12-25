# Phase 35 / Day 665 — Unloading Safely

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 664.
**Checkpoint:** Game library.

Nothing of the library is left when it goes.

## Tasks

- [ ] Its jobs, threads, settings, log channels, `ENGINE_ENSURE` sites and thread-local destructors: each is stopped, removed or forbidden.
- [ ] A check after unload reports what stayed, and the library being still mapped is an error.
- [ ] A test for each kind, under asan and tsan.

**Done:** A library that misbehaves is reported and the editor keeps running.

## Post-implementation code review

(To be filled in when the day is done.)
