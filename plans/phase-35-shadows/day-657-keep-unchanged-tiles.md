# Phase 35 / Day 657 — Keep Tiles That Did Not Change

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 656.

Ninety views a frame become the few that moved.

## Tasks

- [x] A tile's signature: the light's values and tile, then each caster's key, transform, mesh, range, material, material version, pose and weights versions, in caster order. Kept and compared as values; no hash decides that two are equal.
- [x] Skinned casters, instance sets that were edited and trees with wind always count as changed.
- [x] The render origin's move is taken out of the signature, so a walk does not redraw the level.
- [x] A setting-free test switch that draws every tile every frame.
- [x] Test: over a scripted sequence (spawn, move, remove, hide, change material, change pose, move a light, change its size, move the origin, reset the device) the kept atlas is bit for bit the atlas drawn whole. Each step is shown to fail when its field is taken out of the signature.
- [x] Statistics: tiles wanted, drawn, kept, left out; shown in the demos' overlay.
- [x] In the spike 27 of 90 tiles changed each frame of a still level because of rigid objects: name them, and stop writing transforms that did not change.
- [x] Measure the game standing still and in a fight against the design's targets.

**Done:** The kept atlas equals the full one in every step, and a still scene draws no tile.

## Outcome

- **Signature** (`engine/renderer/shadow_cache.{h,cpp}`): per tile, words and positions; `ShadowAtlasMap` holds what each tile was drawn from. Instead of version numbers for materials, the values themselves are compared (template, variant, parameter bytes, bound handles): a material with holes is the only kind whose values change the depth.
- **Always drawn:** skinned casters; cut-out materials with a texture bound by raw handle. Instance sets are compared by a serial number and version, trees by their records, so an edited one is drawn once and an unchanged one kept. No tree wind exists, so nothing is needed for it.
- **Terrain** tiles follow the camera (the morph), so a tile with terrain is drawn when the camera moves.
- **Render origin:** positions are compared in world coordinates with a tolerance of 1/2048 only when the origin differs. The atlas is then **not** bit for bit a fresh one: a redraw around the new origin rounds some texels (140 of 458752 in the test) to the next 16-bit step. The test allows one step there and none elsewhere.
- **The rigid objects of the spike:** none today. Over 60 frames of the game's level 3 of 14 tiles are drawn each frame, all with skinned characters in them, and no rigid caster's values differ between frames, so no transform writes had to be stopped. A scene with idle characters is therefore never drawing no tile; one without skinned casters is (the test's still steps).
- **Each step needs its field.** Removing the light's position, radius, cone, the caster's turn, place, identity, the morph weights or the cut-out values from the signature fails the sequence test. The origin's tolerance is covered by the step that expects no tile drawn.

## Measured

Release build, RTX 3060, 1920x1080, medium, the game's level seen from above, means of 600 frames of the engine's GPU timings, offscreen. The camera and player stand still; a fight was not scripted, so "all tiles drawn" (keeping switched off) stands for the worst case.

| | Shadow passes | All tiles drawn | Lighting, off / medium | CPU draw, off / medium / all drawn |
|---|---|---|---|---|
| 7 enemies | 0.026 ms (3 of 14 tiles) | 0.090 ms | 0.202 / 0.302 ms | 0.73 / 0.86 / 0.92 ms |
| 102 enemies | 0.043 ms (3 of 14 tiles) | 0.110 ms | 0.199 / 0.304 ms | 0.68 / 0.83 / 0.91 ms |

All design targets are met: under 0.5 ms standing still, under 2 ms in the worst case, the comparison adds about 0.1 ms (target 0.7), CPU about 0.15 ms (target 1). The level has no sun shadow.

Affected tests `ran 896 of 5923 tests (phases: 3 4 5 6 28 35; flavors: plain; display: excluded; ...)`, asan `ran 810 of 5054`, all passed; gates and docs pass, and the 31 Vulkan shadow cases pass.

## Post-implementation code review

`/code-review high` on the day's changes: 9 findings, all fixed.

1. A creeping caster could keep its old shadow while the render origin kept moving: a match no longer replaces what is remembered as drawn (test, fails without the fix).
2. A morphed caster drawn unmorphed for want of a job was kept that way: whether it had a job is in the signature (no test: it needs the morph buffer filled).
3. An atlas pass that never ran left the map marked as having contents: it forgets them.
4. A device without the tile-clear pipeline drew over old depth: every tile is then drawn and the whole map cleared (no test: the pipeline does not fail on a test device).
5. One refused caster stopped all keeping: only its tiles are forgotten.
6. An unseen point-light face kept stale depth: it has a tile that is cleared (test, fails without the fix).
7. `STATUS.md` entry added. 8. The fight that was not measured is in `KNOWN-ISSUES.md`. 9. A misplaced comment moved.
