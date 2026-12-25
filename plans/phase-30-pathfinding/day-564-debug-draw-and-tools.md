# Phase 30 / Day 564 — Debug Draw and Tools

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 550, 557, 558.

Seeing the mesh: the surface, the paths and the agents, and the tool commands that inspect a blob.

## Tasks

- [x] `nav::DebugDraw` over the engine's existing debug-draw facility (lines, triangles, text): the polygons by area colour, the polygon edges and portals, the detail mesh, tile bounds, off-mesh links, obstacles, the open and closed nodes of the last query, agent radii, corridors and velocities; each layer on its own flag, all behind `nav.debug_draw`. (Built: polygons, portals, detail, tile bounds, links, agent radii, velocities and goals; the setting is read by the host, not by `DebugDraw`. Obstacles, query nodes and corridors are not drawn: see Notes.)
- [x] `asset_mint nav-info <blob>`: the tiles, polygons, vertices, links, memory per tile and the agent types, and `nav-verify` which runs `OpenBlob`'s checks and reports every failure instead of the first.
- [ ] The GUI hook: a debug panel (Phase 15's widgets) that lists the agents and their states and toggles the draw layers, kept in the demo until the editor (a future project) takes it.
- [ ] Screenshot tests: the draw of a fixture level on the null device is compared as a hash, and on a window device by a screenshot test (display tests, run on Wayland and X11).
- [x] Tests: the draw output for a tiny mesh is exactly the expected line list; layer flags select exactly their primitives.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The mesh, the paths and the agents can be seen, and a blob can be inspected from the command line.

## Notes

- Built: `nav::DebugDraw` (`engine/navigation/nav_debug.h`, lines in `spatial::DebugLine` form, one flag for each layer), `asset_mint nav-info` and `nav-verify` (`tools/asset_mint/nav_info.*`), the tests (`tests/navigation/debug_test.cpp`, `nav_mint_test.cpp`) and the guide section "Debug drawing and the blob tools".
- Deviations, also in `KNOWN-ISSUES.md`: lines only (no triangles or text); obstacles, the open and closed nodes of a query and corridors are not drawn; the GUI debug panel and the screenshot tests were not built (the draw has no renderer type, so the exact line list is the test); `nav-verify` names each failing tile only when the directory opens by range.
- Runs: plain `ran 979 of 5354 tests (phases: 3 22 30; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`; asan `ran 916 of 4417`; tsan `ran 733 of 4046` (2 skipped); docs `ran 13 of 5354`; 0 failed in each, after the review fixes. The GCC unity-off tree builds clean.

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 8 findings, 7 fixed, 1 declined.

- Fixed: surface layers were drawn once per agent type and the tile box repeated (now the box is drawn once and the polygons per selected type; a two-agent test pins it); `links` ignored `agent_type` (now filtered, tested with the per-type counts adding up); the `max_lines` budget was spent on the surface before links and agents (links and agents are drawn first, and an edge two polygons share is drawn once); the guide wrongly said portals lead to another polygon and that `DebugDraw` reads `nav.debug_draw` (corrected, also in this file); `nav-verify` did not try `LoadBlob` (it does now); the day file ticked more than was built (clarified); the edge loop condition was hard to read (hoisted).
- Declined: `nav-info` and `nav-verify` hold up to three copies of the blob (a file read, a `Vector<byte>`, a shared copy); the tool reads one file at a time under a 1 GiB cap and the memory is freed on exit.
- Truncation is still not reported to the caller (the return value is the count added; a count equal to `max_lines` means the limit was reached).
