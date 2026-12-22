# Phase 32 / Day 604 — Port the Simulation Demos

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 603.

The demos are the proof that the shape holds: **every demo in `game/` is ported**, none is left out. These four have a window, a headless or offscreen mode and simulation that must stay deterministic. A demo that cannot be ported shows a gap in `Application`, which is closed there.

## Tasks

- [ ] `particles_demo`: window, `--screenshot`, `--headless`, both simulators, the switch and `--impact`.
- [ ] `physics_demo`: the spawning and the schedule run as ticks; window and `--screenshot`.
- [ ] `navigation_demo`: window, `--screenshot`, `--headless`; agents step on the one clock.
- [ ] `script_demo`: window, `--screenshot`, `--headless`, `--threads`; hot reload still works; `on_fixed_update` follows the clock.
- [ ] Each keeps its command-line options, its screenshot and hash tests pass, and a changed image, hash or output is explained, not re-recorded silently.

**Done:** The four demos derive from `Application`, have no frame loop or system order of their own, and their tests pass.

## Post-implementation code review

(To be filled in when the day is done.)
