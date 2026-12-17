# Phase 30 / Day 565 — The Demo Scene and Benchmarks

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-564.

One scene that uses everything, and the numbers.

## Tasks

- [x] `game/navigation_demo`: a level with stairs, a ramp at the slope limit, a bridge over a street (two layers), water as a costly area, a door that opens and closes, a jump gap with a link, a movable crate as a dynamic obstacle, a crowd of 200 agents crossing a plaza in a ring and a few scripted walkers; keyboard and mouse to place a goal and to push the crate; `--frames N` and `--hash` for tests.
- [x] The demo bakes its mesh at build time through `asset_mint bake-nav` (a generated step in its `build.conf`), so the build proves the minter.
- [ ] Hash tests at 1, 2, 4 and 16 threads, a screenshot test, a window test on Wayland and X11 and the reset-free check (no GPU object of its own).
- [x] `game/navigation_bench`: bake time per tile and per square kilometre, tile rebuild time, path queries per second (short, medium and across the whole level), crowd step time for 100, 500 and 1,000 agents, memory per tile; the numbers are written in the day file and in `docs/guide/navigation.md`, and a regression check compares them to a stored baseline (as the script bench does).
- [x] Tests and docs: the demo's hashes in the guide; the demo and the bench appear in `ARCHITECTURE.md` and `tools/module_deps_check/modules.txt`.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A playable demonstration of every feature runs deterministically and its costs are measured and recorded.

## Notes

- Built: `game/navigation_demo` (`nav_demo_world.*`, `main.cpp`: `--frames`, `--threads`, `--agents`, `--hash`), `game/navigation_bench`, `tests/navigation_demo`, the minted sample `plaza.nav.src`, and the guide section "The demonstration level and the costs" with the hashes and the numbers.
- Deviations (also in `KNOWN-ISSUES.md`): headless demo (no keyboard or mouse, screenshot or window test, so the third task item is only partly done: the hash tests at 1, 2, 4 and 16 threads and the reset-free check (no GPU object) hold); walkers are driven by fixed frames, not scripts; the build step bakes a small sample, not the level; water is painted but `NavSystem` has no area costs; the check has fixed bounds, not a baseline file.
- First ring design (each agent to the opposite side) left 180 of 208 agents blocked in the middle (a head-on swap of two rings); the rings now walk 110 degrees round in opposite directions (204 of 208 arrived after 900 frames, the rest are the walkers that turn round).
- Numbers: in the guide; release build, Linux machine.

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 8 findings (1 important, 6 nits, 1 pre-existing); all fixed.

- Fixed: the ring was placed with libm sine and cosine while its hash is pinned (now a series written with `+ - * /`, the hash re-pinned `8bf2429c967770e7`, equal at 1 and 16 threads in the debug and release builds; the Windows and macOS runs wait in `KNOWN-ISSUES.md`); the day file ticked what was not delivered (the third task, the keyboard and mouse, scripted walkers and the baseline file stay unchecked or are described as deviations) and lacked the run lines and the `STATUS.md` change (both written); the walkers' "go back" code did something else (they now swap with their start places); `CountState`'s comment was wrong; options were counted by hand and numbers were not checked (`sizeof`, a strict parse, `--frames=abc` now exits 2); the bench timed the end-point lookups with the path (only `FindPath` is timed now, a failed query is reported, the memory bound is ten times the number); a redundant `test_label` and a missing `no_dir_label` in the build files.
- Pre-existing, found by the wider gates and fixed here: `host_navigation.c` had no `std_usage_check` allow-list line (Day 563), `nav_api_test.cpp` spelled `uint64_t`, three test files named a variable `system` (read as a C library call), and three hand-written FNV constants in `nav_crowd.cpp`, `nav_mesh.cpp` and `nav_system.cpp` (`container_use_check`; now `Fnv1a64Builder`, the same hashes). The two `shared_unit_check` findings in `engine/asset/view.h` the review named did not fail in this tree.
- Runs after the fixes: plain `ran 858 of 5358 tests (phases: 3 6 10 12 23 29 30; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`; asan `ran 661 of 4420`; tsan `ran 484 of 4049`; docs `ran 13 of 5358`; 0 failed in each; the GCC unity-off tree builds clean.
