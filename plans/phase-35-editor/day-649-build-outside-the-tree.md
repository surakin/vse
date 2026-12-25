# Phase 35 / Day 649 — Building a Project Outside the Engine

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 648.
**Checkpoint:** Projects.

`vsebuild` builds a project that lives elsewhere together with the engine.

## Tasks

- [ ] `vsebuild` takes a project: the engine's folder and the project's sources are both scanned, outputs go under the project.
- [ ] The engine's shaders, tools and fonts are found from the engine's folder.
- [ ] The pak step comes from the project file, with no list of files to keep by hand.
- [ ] A test builds a small project in a temporary directory, incrementally too.

**Done:** A project outside the repository builds and runs from the command line on Linux.

## Post-implementation code review

(To be filled in when the day is done.)
