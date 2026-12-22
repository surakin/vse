# Phase 32 / Day 601 — Interpolation Between Ticks

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 600.

Drawing blends the last two ticks, so motion is smooth at any frame rate.

## Tasks

- [ ] Previous and current world transforms for what moves; the render sync takes `alpha`.
- [ ] Snap on spawn and teleport; physics' `Interpolated`, the camera, skinned poses, particles.
- [ ] Nothing in the simulation reads an interpolated value.
- [ ] Tests: positions at chosen `alpha`, a teleport does not smear, hashes unchanged.

**Done:** A moving scene drawn between ticks matches the expected blend, and simulation hashes are unchanged.

## Post-implementation code review

(To be filled in when the day is done.)
