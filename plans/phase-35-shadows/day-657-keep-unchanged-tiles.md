# Phase 35 / Day 657 — Keep Tiles That Did Not Change

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 656.

Ninety views a frame become the few that moved.

## Tasks

- [ ] A tile's signature: the light's values and tile, then each caster's key, transform, mesh, range, material, material version, pose and weights versions, in caster order. Kept and compared as values; no hash decides that two are equal.
- [ ] Skinned casters, instance sets that were edited and trees with wind always count as changed.
- [ ] The render origin's move is taken out of the signature, so a walk does not redraw the level.
- [ ] A setting-free test switch that draws every tile every frame.
- [ ] Test: over a scripted sequence (spawn, move, remove, hide, change material, change pose, move a light, change its size, move the origin, reset the device) the kept atlas is bit for bit the atlas drawn whole. Each step is shown to fail when its field is taken out of the signature.
- [ ] Statistics: tiles wanted, drawn, kept, left out; shown in the demos' overlay.
- [ ] In the spike 27 of 90 tiles changed each frame of a still level because of rigid objects: name them, and stop writing transforms that did not change.
- [ ] Measure the game standing still and in a fight against the design's targets.

**Done:** The kept atlas equals the full one in every step, and a still scene draws no tile.
