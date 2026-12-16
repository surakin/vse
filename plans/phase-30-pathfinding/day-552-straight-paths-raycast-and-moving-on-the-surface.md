# Phase 30 / Day 552 — Straight Paths, Raycast and Moving on the Surface

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Day 551.

From a polygon corridor to a path an agent can walk, and the local surface queries that follow.

## Tasks

- [ ] `FindStraightPath(start, end, corridor)`: the funnel algorithm over the corridor's portals, returning corners with the polygon and a flag per corner (start, end, off-mesh link); options to add a point at each area change or each polygon crossing.
- [ ] `Raycast(start, end, filter)`: walks the surface along a segment, returns the hit fraction on a wall or the end, the hit normal and the polygons visited.
- [ ] `MoveAlongSurface(start, target, filter)`: slides the position along the walls to the nearest reachable point toward the target and gives the polygons visited (the local movement an agent uses between replans).
- [ ] `FindRandomPoint` and `FindRandomPointAround` taking a seeded generator (the engine's deterministic one; never a global), and `FindPolysAround` (the flood within a radius) for crowd and gameplay uses.
- [ ] Tests: the funnel against a hand-checked table (a zig-zag corridor, a straight one, a corner exactly on a vertex); raycast against walls and edges, parallel rays, a ray starting outside the mesh; the straight path is never longer than the polygon path's centre line; random points are always on the mesh and the same for a given seed.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A corridor becomes a short straight path, and rays, sliding and random points work on the mesh.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
