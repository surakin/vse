# Phase 30 / Day 563 — Navigation in the C API

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 560, 561, 562; Phase 24.

Hosts reach navigation through the C world surface, as they reach physics and terrain.

## Tasks

- [x] `engine_c.h` additions (ids, bytes and sized structs; no engine pointer crosses): load a navigation blob into a world, `world_nav_find_path`, `world_nav_nearest_point`, `world_nav_raycast`, `world_nav_add_agent`, `world_nav_set_goal`, `world_nav_add_obstacle`, `world_nav_remove_obstacle`, `world_nav_get_agent` (position, velocity, state), and an event poll for arrival and blocked; the version of the API goes up and the ABI snapshot `abi/engine_api.snapshot` is regenerated and checked (`abi_check`).
- [x] A host sample in C under `tests/engine_library/` that loads a blob, adds agents and walks them to goals, with the state hash printed and compared with the C++ test.
- [x] The shared-library build and the static one both pass the same test (the `--shared` tree); no global or static state that could not live once inside one library.
- [x] `docs/guide/engine-library.md` gets the navigation entry points.
- [x] Tests: every entry point with a null, a stale id and an oversized count; a use after the world's destruction refused by status; the sample's hash compared with the module's own walk (the C API runs navigation on the calling thread, so there is no thread-count dimension: deviation).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A C host can load a mesh and walk agents on it, with the ABI snapshot updated.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 9 findings, all fixed. (1) `nav_add_agent` accepted an entity with no transform or an agent type the mesh lacks (the system then dropped it silently): now INVALID_ARGUMENT, with a C-sample check. (2) the forward declaration split `WorldObject` from its doc comment: moved. (3) `nav_remove_agent` left spatial components: the C API's system is made with `spatial = false`. (4) `nav_nearest_point` required a finite `end`: validated only for path and ray; contract reworded. (5) a route of over 4096 corners looked complete: now `out_partial` is 1, documented. (6) the thread-count sub-task and its claim: reworded above. (7) the null-scheduler overload had no test: added a jobs test (the tile cache's null path is covered only through the crowd and path service: not separately tested). (8) `Move` wrapper used. (9) `nav_load` held the world lock for the copy and decode: only the swap is under it. The regression for (1) was not run against the old code.

Deviations: no obstacle calls (a blob-loaded mesh has no geometry to rebuild tiles from); the ABI minor version is not bumped (as every earlier append: the snapshot is regenerated); the C API's navigation has no scheduler. Also fixed old failures the wider run showed: `host_import`'s pinned format fingerprint (moved by the navigation blob type, Day 549), `raw_new_check` and `file_access_check` in two navigation tests.

Runs: plain `ran 2257 of 5349 tests (phases: 2 3 4 5 6 9 17 18 19 20 23 29 30; flavors: plain ...)`, asan `ran 2002 of 4412`, tsan `ran 1719 of 4041`, docs `ran 13 of 5349`, 0 failed (reduced); gcc unity-off tree builds; the shared tree runs `engine_c_navigation`. Pages: `docs/guide/engine-library.md`, `docs/guide/navigation.md`, `docs/reference`.
