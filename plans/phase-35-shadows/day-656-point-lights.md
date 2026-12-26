# Phase 35 / Day 656 — Point Lights

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 655.

The game's lights.

## Tasks

- [x] Six tiles for a point light, allocated together or not at all; faces no caster touches are cleared and not drawn; faces outside the camera's view of the light's sphere are left out.
- [x] The shader picks the face from the largest axis, projects and compares inside the tile with the margin of Day 648.
- [x] The bias in world units, so the near and the far part of a face behave alike.
- [x] Tests: a box in each of the six directions; a wall along each seam between two faces has no line of light or dark; a light inside a room lights nothing outside it; a light within its near distance of a wall.
- [x] Frames of the game's level offscreen, before and after, saved in the day's record.

**Done:** A lamp in a room no longer lights the next room, and the seams between faces do not show.

## Notes

- "Allocated together or not at all" is the planner of Day 655: a light's request names six tiles, and it gets all of them or none.
- A face with no casters needs no test of its own: the atlas is cleared whole and nothing is drawn into it. A face the camera cannot see into (`PointFaceSeen`, `ShadowView::unused`) is not culled or drawn; its view keeps its place so that the shader's `first + face` holds.
- "The bias in world units" needed no new code: the normal offset already grows with the distance from the light (Day 655), the slope bias is per texel and the constant part is one step of the map. The far grazing floor (14 m from a lamp, D16) is free of acne at every preset. The constant step is larger in metres far from a lamp than near it (about 6 cm at 14 m).
- A lamp nearer to a wall than 5 cm: the wall's lit side is unaffected. The wall does not cast from that lamp (the documented near distance).
- The unity build's new grouping exposed two names shared by older shadow tests (`kDegrees`, `HasShadows`); renamed.

## Frames of the game's level

![off and medium, top down and first person](day-656-frames.png)

`game --screenshot` at `renderer.shadows=off` and `medium`; the title menu covers the middle. The outer faces of the walls, which the lamps inside lit through the wall, are dark with shadows on, and the pillars cast. No acne seen.

## Post-implementation code review

`/code-review high`, 4 findings, all fixed:

1. Atlas tiles could go to lights the light buffer then left out, so a drawn light lost its shadow: shadows are planned for the lights `FrameResources::LocalLightSlots` lists, those that are drawn (test).
2. A doc comment still said the atlas was the spot lights'.
3. The day file and `STATUS.md` lacked the run lines and the outcome.
4. The guide said every tile is drawn every frame, against its own note about unseen faces.

**Done:** a lamp in a room lights nothing outside it, and the seams between faces do not show (`tests/rhi/point_shadow_gpu_test.cpp`). Guide page: `docs/guide/renderer.md`.

## Runs

On Linux, final code:

- `--affected` plain: `ran 769 of 5918 tests (phases: 3 4 5 6 35; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`: all passed. asan: `ran 690 of 5049`, all passed.
- `-L docs`: `ran 13 of 5918`, all passed. Gates: `ran 198 of 5918`, 193 passed, 5 skipped.
- The `[shadows]` Vulkan GPU tests (30 cases) pass with `ENGINE_RHI_REQUIRE_GPU=1`; the DXIL and Metal module tests still fail until Days 664 and 665.
- Clang unity and GCC `--unity=off` builds clean. tsan not run: the day adds no concurrency.
