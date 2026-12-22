# Phase 32 / Day 601 — Interpolation Between Ticks

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 600.

Drawing blends the last two ticks, so motion is smooth at any frame rate.

## Tasks

- [x] Previous and current world transforms for what moves; the render sync takes `alpha`.
- [x] Snap on spawn and teleport; physics' `Interpolated`, the camera, skinned poses, particles.
- [x] Nothing in the simulation reads an interpolated value.
- [x] Tests: positions at chosen `alpha`, a teleport does not smear, hashes unchanged.

**Done:** A moving scene drawn between ticks matches the expected blend, and simulation hashes are unchanged.

## Post-implementation code review

`/code-review high` over the day's work: 6 findings (3 important, 3 nits).

1. With two ticks in a frame, a destroyed entity stayed on screen: each `Schedule::Run` ended a removal frame. `Schedule::RunSimulation` and `RunRender` split the stages; only the render pass ends the removal frame, and only after a tick. Fixed, with a test.
2. A camera made before the first tick glided in from the origin. An entity is blended from the second `Record` that sees it. Fixed; test seen failing.
3. Teleports made by scripts or physics calls are blended as motion. **Not fixed**: filed in `KNOWN-ISSUES.md`; the simulation has no way to tell the drawing side without depending on it.
4. A `Snap` during a tick also stopped the next tick's blend. It now carries over only when something was drawn since the last `Record`. Fixed; test seen failing.
5. `Snap` with a stale id wiped the record of the entity now in the slot. Fixed.
6. Values written outside a tick are blended too. **Declined as a behaviour change**, documented in the header and `docs/guide/main-loop.md`: telling the two apart needs a second capture after every tick.

**What the tasks' list became:** physics needs no `Interpolated` here, since a fixed tick writes the step's pose to the entity and the history blends it like any other. Particles are not blended (`KNOWN-ISSUES.md`), nor are terrain, instance sets and trees, or morph weights.

**Runs** (Linux): `scripts/test-phase.sh --affected --flavor all`, `ran 2585 of 14579 tests (phases: 3 5 17 18 19 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, 2477 passed, 108 skipped. Not the full suite. `build/vse-gcc-nounity` builds.
