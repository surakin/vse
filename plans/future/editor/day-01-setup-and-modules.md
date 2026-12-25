# Editor project / Day 1 — Phase Setup and Modules

**Phase:** [Editor Tooling](../editor.md)
**Depends on:** Phase 34.
**Checkpoint:** Projects.

Make room for the editor without breaking the layering.

## Tasks

- [ ] `CURRENT_PHASE` becomes the project's phase number; lines in `tests/phases.txt` and `tests/module_map.txt` for the new directories.
- [ ] Decide and record the modules: the editor program (`editor/`), its public interface for projects (`engine/editor_api`: applets, commands, inspectors, the project registry) and the project file (`engine/project`); `ARCHITECTURE.md` and `tools/module_deps_check/modules.txt` say what each may depend on.
- [ ] An empty editor program builds on Linux in both unity modes and with both compilers.

**Done:** The gates pass with the new modules, and `vsebuild build editor` builds it.

## Post-implementation code review

(To be filled in when the day is done.)
