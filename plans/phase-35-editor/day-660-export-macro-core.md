# Phase 35 / Day 660 — Exports: the Core

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 659.
**Checkpoint:** Game library.

The marked interface, from the bottom up.

## Tasks

- [ ] The export and import macro in `build_defs.h` (not `ENGINE_API`), empty in static builds.
- [ ] Mark foundation, jobs, ECS, scene and simulation.
- [ ] A gate `export_check`: a public header of a marked module has no unmarked out-of-line symbol.
- [ ] Header statics are reviewed against `tools/shared_state_check/allowlist.txt`, `ENGINE_ENSURE`'s site list among them.

**Done:** A library using the core links and loads with `--no-undefined`.

## Post-implementation code review

(To be filled in when the day is done.)
