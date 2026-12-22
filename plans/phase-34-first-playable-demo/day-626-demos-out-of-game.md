# Phase 34 / Day 626 — The Demos and Benchmarks Move out of game/

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 625.

`game/` is the engine's game project, by convention; everything in it today moves elsewhere.

## Tasks

- [ ] The demos, the input probe, `hello_window` and their shared code (`common`) move to `demos/`; the `*_bench` programs to `benches/`. A move only: no change to any program's code beyond its paths.
- [ ] The build tool scans the new folders (`kScanRoots`, the directories it lists for build files) and its fixtures and tests follow.
- [ ] Every gate that names `game/` covers the new folders too (`std_usage_check`, `module_deps_check`, `shared_unit_check`, the boundary and settings gates and the rest), shown by a planted violation that each still finds.
- [ ] `tests/phases.txt`, `tests/module_map.txt`, reference images, golden files, `scripts/`, the CI workflow's path filters, `.clang-format-ignore` and the generated build paths.
- [ ] `ARCHITECTURE.md`, `CLAUDE.md` (the convention, and every place that says `game/`), `README.md`, `BUILD.md`, the guides and tutorials; old day files and dated log entries are history and stay.
- [ ] Then `game/` is created for the game: `assets/`, `assets.project`, and what the scan needs.

**Done:** No demo or benchmark is left in `game/`, the full suite passes, and each gate still refuses its planted violation in every folder it covers.

## Post-implementation code review

(To be filled in when the day is done.)
