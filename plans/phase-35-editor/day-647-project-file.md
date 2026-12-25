# Phase 35 / Day 647 — The Project File

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 646.
**Checkpoint:** Projects.

One file that says everything about a project.

## Tasks

- [ ] Design the format: name, engine source folder, settings, and what `assets.project` holds today (sources, output, pak, exclusions, per-extension rules).
- [ ] `engine/project`: read, validate (a hostile or damaged file is refused with a line number) and write it, keeping comments.
- [ ] Paths relative to the project's folder, checked on both path styles.

**Done:** Tests read, refuse and rewrite project files; public API documented.

## Post-implementation code review

(To be filled in when the day is done.)
