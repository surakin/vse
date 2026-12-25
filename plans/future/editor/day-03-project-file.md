# Editor project / Day 3 — The Project File

**Phase:** [Editor Tooling](../editor.md)
**Depends on:** Day 2.
**Checkpoint:** Projects.

One file that says everything about a project.

## Tasks

- [ ] Design the format: name, engine source folder, settings, and what `assets.project` holds today (sources, output, pak, exclusions, per-extension rules).
- [ ] `engine/project`: read, validate (a hostile or damaged file is refused with a line number) and write it, keeping comments.
- [ ] Paths relative to the project's folder, checked on both path styles.

**Done:** Tests read, refuse and rewrite project files; public API documented.

## Post-implementation code review

(To be filled in when the day is done.)
