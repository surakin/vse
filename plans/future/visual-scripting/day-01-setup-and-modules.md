# Visual scripting project / Day 1 — Project Setup and Modules

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Phase 27 (scripting).
**Checkpoint:** Language and checker.

Make room for the compiler without letting a runtime module see it.

## Tasks

- [ ] `CURRENT_PHASE` becomes the project's phase number; lines in `tests/phases.txt` and `tests/module_map.txt` for the new directories (`engine/script_graph`, `tests/script_graph`).
- [ ] The module `engine/script_graph` (decision 14) in `ARCHITECTURE.md` and `tools/module_deps_check/modules.txt`: it may depend on `script` (the registry's descriptions, the component catalogue), `asset` and the foundation; **no engine module depends on it**, only tools, the editor and tests.
- [ ] A gate for that last rule, in the manner of `asset_boundary_check` for `asset_import`: a runtime module that includes a `script_graph` header fails, with a planted violation among its fixtures.
- [ ] `docs/reference/modules.txt` names the module's public headers; an empty library and an empty test target build on Linux in both unity modes and with both compilers.
- [ ] `KNOWN-ISSUES.md`: the spikes' runs on Windows, macOS and a second Linux machine are listed as waiting (Days 30 and 31 do the first two).

**Done:** The gates pass with the new module, the planted violation fails its gate, and `vsebuild build script_graph` builds it.

## Post-implementation code review

(To be filled in when the day is done.)
