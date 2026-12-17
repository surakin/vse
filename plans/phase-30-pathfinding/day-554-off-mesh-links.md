# Phase 30 / Day 554 — Off-Mesh Links: Jumps, Ladders and Doors

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 548, 550, 552.

Connections that are not ground: baked into the mesh, searched like edges and flagged for the mover.

## Tasks

- [x] `nav::OffMeshLink` (two endpoints, radius, direction, area, flags, a user id), placed in the `.nav.src` source or added at run time with `AddLink`; at bake the endpoints snap to the surface and the link is stored in the tile that holds its start.
- [x] Search: a link is an edge with its own cost; `FindPath` crosses it, `FindStraightPath` flags the corner with the link and its user id so the mover knows to jump or to climb; a closed link (a locked door) is a flag the filter excludes, toggled at run time with a status, without a tile rebuild.
- [x] Doors as links with state: `SetLinkEnabled(id, bool)` takes effect for queries started after it and invalidates the paths that cross it (Day 558 repairs them).
- [x] Automatic jump links as an option: a drop-down from a ledge within the agent type's drop height generates a one-way link at bake.
- [x] Tests: a gap crossed by a jump link, a ladder as a vertical link, a door opened and closed with the route changing both ways, a one-way drop, an endpoint far from any surface refused at bake with a message.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Jumps, ladders and doors are part of the route and can be switched at run time.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 7 findings, 6 fixed, 1 partly declined.

- **Straight path picked its own link (important), fixed:** `FindStraightPath` chose among links joining the same two polygons by length alone, so it could report a link the filter excludes. It takes an optional `const Filter*` (the one the route was found with) and then prices links like the search. Regression: `a refused link uses no id, and the straight path follows the filter's choice of link` (fails with `nullptr`: user id 100 instead of 200).
- **One-way links joined components (important), fixed:** `Connected`/`IsReachable` claimed a route back over a drop. Only two-way links join components now; documented on `Connected` and `IsReachable`. `GenerateDropLinks` therefore also checks for an existing link between the two polygons (`HasLinkBetween`) so a second call adds none. Regression: the drop test checks `!Connected` and `!IsReachable` and the second call adds 0.
- **Refused add left a dead slot (nit), fixed:** the ends are snapped first (`SnapLink`); a refused link adds nothing, uses no id and does no refresh. Regression: the next accepted link has id 1.
- **`GenerateDropLinks` left entries on `Budget` (nit), fixed:** the candidates of the call are rolled back. Not tested: reaching `kMaxOffMeshLinks` needs 65535 links.
- **Minter took generated ids by position, accepted repeated keys (nit), fixed:** generated links are the ids not present before the call; a repeated `area`/`flags`/`user` is refused (test added).
- **Damaged-blob test hid a status with `(void)` (nit), fixed:** the status is checked and the radius, agent, two-way and reserved bytes are damaged on purpose.
- **STATUS/day file/KNOWN-ISSUES not updated yet (nit), done in this commit;** the second `namespace` block was folded into the first.

Runs: plain `ran 887 of 5261 tests (phases: 3 22 30; flavors: plain; ...)`, asan `ran 827 of 4327`, tsan `ran 644 of 3956` (2 skipped), docs `ran 13 of 5261`; 0 failed in each (reduced runs). GCC, unity off: navigation, tests and asset_mint build clean and the navigation tests pass.
