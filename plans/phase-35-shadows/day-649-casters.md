# Phase 35 / Day 649 — Casters the Camera Does Not See

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 648.

The G-buffer writes records for visible objects only. Shadows need the others too.

## Tasks

- [ ] `ShadowCasters::Gather(scene, views)`: for each view the casting objects in its frustum (through the scene's hierarchy), and one list of all of them, each once, in slot order.
- [ ] Left out: hidden and no-shadow objects, blended materials, meshes that are missing or not ready. Counted, never fatal.
- [ ] Records and joint palettes for casters the G-buffer did not write. `FrameResources` gets room for them of its own, so shadows never take a visible object's place; a full buffer drops casters, counted.
- [ ] Morph jobs are shared with the G-buffer's; a caster out of view gets its own job.
- [ ] Direct3D 12's object index stream has 65,536 entries: the limit is checked and counted here too.
- [ ] Tests on the null device: an object behind the camera and in front of the sun is a caster; an object seen by the camera and by four views has one record; a scene with twice the room drops casters and no visible object; a skinned caster out of view has its palette.
- [ ] A benchmark line: gathering for 4 and for 90 views over 1,000 and 10,000 objects.

**Done:** Every caster has the data to be drawn, whatever the camera sees.
