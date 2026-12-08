# Phase 35 — Pathfinding and Navigation

**Added:** 2026-12-09 (the user's request: a phase about pathfinding, no day plans yet). Placed last in the roadmap so that no phase had to be renumbered; moving it before Phase 30 (the first playable demo, which would use it) means renumbering Phases 30-34 in the same commit (CLAUDE.md, "Phases are whole numbers").
**Depends on:** Phase 18 (the spatial module: its queries and BVHs), Phase 17 (ECS), Phase 2 (the job scheduler), Phase 22 (the asset pipeline: minted blobs), Phase 25 (physics: colliders and the height-field), Phase 27 (scripting: bindings), Phase 28 (terrain and instances). Needs no later phase; Phase 30's demo and Phase 31's editor (navigation overlays, bake buttons) are its first clients if it is built before them.
**Goal:** agents that find and follow routes through a world: a walkable-space description built from the level's geometry, path queries over it, and movement along the path that avoids other agents, all as one engine module that gameplay, scripts and hosts use, so no game writes a private A* or "walk to" scan (as with Phase 18's rule for spatial queries).
**Definition of done:** (to be settled with the day plans) an agent placed in a minted level finds a route to a point, follows it on a floor with steps, slopes, doors and a moving obstacle, a crowd of agents reaches goals without overlapping, the results are identical at any thread count and on every platform within the determinism rule chosen below, and the module is reachable from scripts and the C API.

## Key deliverables (to be expanded into day-by-day tasks before the phase starts)

- **A navigation representation** built offline from level geometry, terrain (`HGHT`) and instance sets, and minted like every asset (a navigation blob: deterministic bytes, versioned, checked on load as untrusted input). Candidates: a tiled navigation mesh over voxelized walkable surfaces, waypoint graphs, grids for 2D and tile games. The choice is the phase's first spike.
- **Queries:** nearest point on the navigation surface, path between two points (with the cost of each area type and per-agent filters), raycast along the surface, reachability, and a path that can be asked for and resumed over several frames (a query is a job, never a stall of the frame).
- **Movement:** path following with corner smoothing, steering, local avoidance between agents, off-mesh links (jumps, ladders, doors), agent radius, height and slope limits per agent type.
- **Dynamic worlds:** obstacles that appear and disappear (a door, a crate), tiles rebuilt on change on the job system, and paths that notice the change and repair themselves.
- **ECS and scripting:** components for agents and goals and a system that steps them; `nav.*` script bindings marked `world-read` or `world-write` per the scripting rules; entries in the C API's world surface.
- **Debug draw and tools:** the navigation surface, the path and the agents' radii through the existing debug-draw facilities; a bake command in `asset_mint`.

## Notes / open questions (for the day plans)

- **Own implementation or a vetted library?** The zero-third-party rule says implement it; the navigation mesh builder (voxelization, region building, contours, polygon merging) is the largest part. If a library is considered, it needs its own individually justified entry in `PLAN.md` like FreeType and SQLite, and a spike first.
- **Determinism:** the physics rule (bit-identical across machines, `+ - * /` and `Sqrt` only) is expensive for a path finder; the audio and script rules are weaker. Which one applies decides whether the builder and the queries may use libm freely, and whether replays and lockstep networking can rely on paths.
- **3D, 2D or both:** walkable surfaces over 3D levels, plus grids and tile maps for 2D games.
- **Large worlds:** tiles streamed with the world (Phase 34's world streaming), hierarchical search over tiles, and memory budgets.
- **Threading:** queries and rebuilds run on the job scheduler; the result must not depend on the thread count (as in `tests/script`, `tests/physics`).
- **Platform and RHI:** none; this phase is CPU only and portable, so Windows and macOS builds come with it, the Mac and the PC checking as in earlier phases.
- Full day-by-day breakdown deferred until the user schedules the phase; the end-of-day review, the closing full run and the documentation day follow the usual rules.
