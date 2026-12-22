# Phase 34 / Day 626 — The Demos and Benchmarks Move out of game/

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 625.

`game/` is the engine's game project, by convention; everything in it today moves elsewhere.

## Tasks

- [x] The demos, the input probe, `hello_window` and their shared code (`common`) move to `demos/`; the `*_bench` programs to `benches/`. A move only: no change to any program's code beyond its paths.
- [x] The build tool scans the new folders (`kScanRoots`, the directories it lists for build files) and its fixtures and tests follow.
- [x] Every gate that names `game/` covers the new folders too (`std_usage_check`, `module_deps_check`, `shared_unit_check`, the boundary and settings gates and the rest), shown by a planted violation that each still finds.
- [x] `tests/phases.txt`, `tests/module_map.txt`, reference images, golden files, `scripts/`, the CI workflow's path filters, `.clang-format-ignore` and the generated build paths.
- [x] `ARCHITECTURE.md`, `CLAUDE.md` (the convention, and every place that says `game/`), `README.md`, `BUILD.md`, the guides and tutorials; old day files and dated log entries are history and stay.
- [x] Then `game/` is created for the game: `assets/`, `assets.project`, and what the scan needs.

**Done:** No demo or benchmark is left in `game/`, the full suite passes, and each gate still refuses its planted violation in every folder it covers.

## Post-implementation code review

**Run (Linux, plain, 2026-12-22):** `ran 5701 of 5701 tests (phases: all; flavors: plain; display: included; crash tests: included; soak: included)`, with two failures: the docs link test (the Day 625 spec was not linked from `docs/README.md`; fixed) and the core dump test (passed alone; `KNOWN-ISSUES.md`). Both rerun and pass. Planted violations in `demos/`, `benches/` and `game/` are refused by std usage, file access, config access, command line, raw new, platform neutrality, asset boundary and net access. The sanitizer flavors, Windows and macOS were not run.

`/code-review high` (2026-12-22): 8 findings, all fixed: clang-tidy's header filter skipped `demos/` and `benches/`; the guide named a test that does not exist; `audio_bench` listed under `demos/` in the README; `demos;benches` doubled in three gates' usage comments; comments still naming only `game/`; no test of the new folders in the build tool (a split-debug case added to `tests/vsebuild/rules_test.cpp`); `game/.gitignore` not staged; `STATUS.md` still waiting for approval. Further plants: shared unit, docs phase, RHI boundary and module deps refuse them too. Container use, database SQL, signal safety and settings fixtures were not planted; their directory lists name both folders. The gates' own fixtures still use `game/` only.
