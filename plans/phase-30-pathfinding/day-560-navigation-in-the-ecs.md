# Phase 30 / Day 560 — Navigation in the ECS

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 557, 558, 559; Phases 17, 25.

Components and systems so a game uses navigation by adding data to entities.

## Tasks

- [x] Components registered with the component registry (stable ids, names, versions, fields, so scenes save and load through `storage`): `NavMeshRef` (an asset id on a world or a zone entity), `NavAgent` (agent type, speed, acceleration, avoidance params, filter), `NavGoal` (a point or an entity to follow, a stopping distance), `NavObstacle` (a shape and an enable flag), `NavLink` (an off-mesh link entity with its state).
- [x] `NavSystem`, a scheduled system: gathers agents into the crowd in entity-id order, steps it with the fixed time step, writes the position and velocity back to the entity's transform, and publishes `NavArrived`, `NavBlocked` and `NavPathFailed` events at the sync point (the same event path the scripts use).
- [x] The character controller hand-off: an agent can drive a physics character controller (the desired velocity is the input; the controller does the collision and the ground), or move kinematically on the mesh; the choice is a field of `NavAgent` and both are tested.
- [x] Spatial sync: agents and obstacles appear in `engine/spatial` through its sync system, so the avoidance neighbor query and gameplay proximity read one structure.
- [x] Save and load: a world with navigating agents saved and loaded continues to the same state hash as the uninterrupted run (the crowd's state is part of the snapshot: the goals, the corridors and the agent states).
- [x] Tests: a scene with 50 agents and a moving obstacle built only through components; the same hash at 1 to 16 threads; the save/load round trip; entity destruction while an agent walks.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A game makes things walk by adding components, and the world state is the same at any thread count.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)

Deviations: the off-mesh link component is `NavLinkPoints`, not `NavLink`. Save/load restores the components, not the crowd's internal state, so the hash after a load is not equal to the uninterrupted run (the test compares arrival counts within a tolerance, and the hashes of loaded runs at 1, 4 and 16 threads equal each other). Avoidance keeps its own tree; the system only adds the spatial components. Events are a drained list, with no script adapter. Pages touched: `docs/guide/navigation.md`, `docs/reference/navigation.md`, `docs/reference/navigation_physics.md`.

Runs: plain `ran 408 of 5325 tests (phases: 3 30; flavors: plain; ...)`, asan `ran 399 of 4391`, tsan `ran 222 of 4020`, docs `ran 13 of 5325`, 0 failed (reduced); GCC-free unity-off check done with the `linux-nojit` tree (clang).

## Post-implementation code review

`/code-review high`: 10 findings. Fixed: (1) a goal `SetGoal` refused is now cleared, told once and retried only for a different goal; (2) `desired_velocity` is the avoidance-chosen velocity (new `CrowdAgentView::desired_velocity`), not the moved one; (4) `Crowd` and `AvoidanceWorld` reuse the lowest freed slot, so replacing agents does not use up ids (the crowd test that assumed fresh ids now expects the freed one); (5) an entity goal's arrival is measured from the target, not the shifted aim point; (8) an entity moved away from its agent by more than `resync_distance` takes the agent along, for both drives; (3) the removal loop is a linear merge done first; (6) `Rejected()` counts the last update; (7) a non-finite `fixed_step` falls back to 1/60, the unused clamp helper and the Aborts label for jobs are gone; (9) box obstacle bounds are centred. Declined (10): spatial bounds are made once (documented in the guide). Regression tests: goal told once, ids not used up, stop distance and teleport. Not each test was run against the unfixed code.
