# Phase 35 / Day 659 — Component Types Across Modules

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 658.
**Checkpoint:** Game library.

One type has one id in every module, and can be replaced.

## Tasks

- [ ] Identify a component by a stable name; decide between required `kComponentName` and the type's signature, and refuse two different types under one.
- [ ] Registering again replaces the functions; removing a module removes its types, refused while a world holds them.
- [ ] Tests with more reloads than the table has places.

**Done:** The ECS tests pass with types replaced and removed.

## Post-implementation code review

(To be filled in when the day is done.)
