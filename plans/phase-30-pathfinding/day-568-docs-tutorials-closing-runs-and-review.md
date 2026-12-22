# Phase 30 / Day 568 — Docs, Tutorials, Closing Runs and the Phase Review

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-567.

Close the phase.

## Tasks

- [x] Tutorials and the mental-model introduction (CLAUDE.md: they wait for the phase's last day): "Making a Level Walkable" (bake a mesh, load it, find a path), "A Crowd That Does Not Collide" (agents, goals, avoidance), "Doors and Moving Crates" (links and obstacles), compiling samples in `docs/samples`; glossary terms (navigation mesh, polygon, portal, funnel, corridor, off-mesh link, area, filter, tile cache, flow field); the guide `docs/guide/navigation.md` complete; no phase or day names (`docs_phase_check`).
- [x] `PLAN.md` (roadmap row to complete, progress log, assumption #35 as built), `CLAUDE.md` bullet as built, `ARCHITECTURE.md`, `BUILD.md`, `STATUS.md`, `KNOWN-ISSUES.md`, `tests/module_map.txt` and `tools/module_deps_check/modules.txt` current.
- [x] **The phase's last day runs the whole suite in every flavor:** `scripts/test-phase.sh --all --flavor all`, `scripts/test-phase.sh --all -L docs` and the demo (`navigation_demo` in a window with validation on Wayland and X11, 1,000 frames); record every `ran X of Y` line here; the Windows and macOS runs are Days 566 and 567's.
- [x] **The end-of-phase review is uncapped (CLAUDE.md):** `/code-review high --max-findings all` over the whole phase's diff (from the commit before Day 541 to the working tree), with extra scrutiny on the blob's untrusted parsing, the generation checks of every reference, the node pool and sliced query bounds, the tile swap and its salt, the crowd's fixed order and the determinism claims; verify, fix or decline each finding as above and record the count and outcome here.
- [x] `CURRENT_PHASE` stays 30 until the next phase's first day changes it (Phase 33, the first playable demo, once its day files exist; it will use this module for its characters).
- [x] The Phase 33 plan is amended: the demo's agents use `engine/navigation`, and its day files get the navigation entry points.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Phase 30 is documented, the whole suite passes in every flavor on Linux, the Windows and macOS days are recorded and the uncapped review's findings are resolved.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

Uncapped `/code-review high --max-findings all` over the whole phase (`a205849d`, the commit before Day 541, to the working tree): **9 findings; 8 fixed, 1 declined (documented)**.

Fixed (each with a regression test that fails without the fix, run against the unfixed engine code):
- `Crowd::CollectPaths` kept requesting with a goal polygon whose tile was replaced, so an agent waited forever: the goal is now snapped again (Blocked when nothing is near). Test: `NavCrowd: an agent whose goal's tile was replaced ...`.
- `NavMesh::SetPolyFlags` and `SetOffMeshLinkEnabled` rebuilt the components inside a batch that had removed a tile, reading a missing tile (a crash): they now defer to the batch's end. Test in `offmesh_test.cpp` (crashed with signal 11 before).
- Off-mesh link ids counted dead entries against `kMaxOffMeshLinks` (a moving link ran out after about 65,535 changes): the lowest removed id is used again once all have been handed out; the header and guide say so.
- `CheckTile` accepted a portal on an edge that is not on the tile's border: refused now (`NavBlob: a tile that lies ...`).
- `TileCache::Update` refreshed the mesh after every swapped tile: one batch per frame now.
- `CoarseGraph::IsCurrent` ignored which mesh the graph was synced with: it remembers the mesh and a graph of another mesh is not current (`NavStream: a graph synced with one mesh ...`).
- `NavMesh::AddTile` accepted a tile baked on a grid with a smaller tile size: refused with `InvalidParam` (`NavMesh: a tile baked on a grid of another tile size ...`).
- The crowd header said agent ids are never reused, but the lowest freed one is: header and guide corrected (the ids are valid until the agent is removed; `NavSystem` is the only holder).

Declined: the 16-bit tile salt wraps after 65,535 replacements of one tile, so a reference held across that many replacements validates again. Widening the 64-bit references is a format change for a case (a reference held for about 18 minutes of rebuilds every frame) the module's rule already forbids (references are refreshed from positions); `refs.h` now says it.

## Closing runs (Linux, 2026-12-18)

- `scripts/test-phase.sh --all --flavor all`: `ran 13840 of 13840 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 547 s`; 13533 passed, 0 failed, 307 skipped.
- `scripts/test-phase.sh --all -L docs`: `ran 13 of 5363 tests` (the label's tests), all passed, `docs_samples` included (three new tutorials, 130 samples).
- The demo: `navigation_demo --frames 1000 --set renderer.validation=on --set renderer.sync_validation=true` in a Wayland window and in an X11 window (Xwayland): both finished, no validation message.
- GCC, `--unity=off` (`build/check-gcc-nounity`): `navigation`, `navigation_tests` and `navigation_demo` build clean.
- Plain `--affected` after the fixes: `ran 445 of 5363 tests (phases: 3 30; flavors: plain; ...)`, all passed but `docs_check`, which failed until `docgen reference` was run again; it passes in the `-L docs` run.
- The Windows run (Day 566) is the user's; Day 567's macOS runs are recorded in its file.

