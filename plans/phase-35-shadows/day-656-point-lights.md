# Phase 35 / Day 656 — Point Lights

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 655.

The game's lights.

## Tasks

- [ ] Six tiles for a point light, allocated together or not at all; faces no caster touches are cleared and not drawn; faces outside the camera's view of the light's sphere are left out.
- [ ] The shader picks the face from the largest axis, projects and compares inside the tile with the margin of Day 648.
- [ ] The bias in world units, so the near and the far part of a face behave alike.
- [ ] Tests: a box in each of the six directions; a wall along each seam between two faces has no line of light or dark; a light inside a room lights nothing outside it; a light within its near distance of a wall.
- [ ] Frames of the game's level offscreen, before and after, saved in the day's record.

**Done:** A lamp in a room no longer lights the next room, and the seams between faces do not show.
