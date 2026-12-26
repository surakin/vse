# Visual scripting project / Day 5 — Declared Events

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 4.
**Checkpoint:** Language and checker.

Decision 13: an event has a name and payload fields, declared once.

## Tasks

- [ ] An event declaration: name, payload fields with types, whether it is sent to all or to one entity. A text source for a project's events, read by `script_graph`; limits and failure by value (untrusted input).
- [ ] The engine's own events declared in code by the modules that emit them (`on_collision_*`, `on_trigger_*`, `on_input`, `on_asset_loaded`, `on_script_error`), through one registry the catalogue reads.
- [ ] A test per engine event that the declared payload is what is emitted.
- [ ] Where a project's declarations live until the editor's project file exists: recorded in the day file (a file named on the minter's command line is enough for checkpoints 1 to 4).
- [ ] Hand-written Lua is not restricted: it may still emit any name. Recorded in the guide.

**Done:** The engine's events and a sample project's events can be listed with typed payloads, and a wrong declaration is refused with its line.

## Post-implementation code review

(To be filled in when the day is done.)
