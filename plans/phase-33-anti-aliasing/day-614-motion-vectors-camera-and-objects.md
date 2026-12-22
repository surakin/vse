# Phase 33 / Day 614 — Motion Vectors: Camera, Objects, Instances

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 611.

Motion is per drawn frame, not per tick: the previous frame's position of each surface, without jitter.

## Tasks

- [x] A fifth G-buffer target `gbuffer_motion` (`RG16_Float`) as a shader permutation, present only when a pass asks for it; `taa` needs `max_color_attachments >= 5`, else it resolves to `smaa`.
- [x] `FrameData` gains the previous unjittered view-projection (update its size assertion and every shader that declares it).
- [x] `RenderScene` keeps each live object's transform of the previous drawn frame: a new, re-added or snapped object has none (zero motion). Instanced sets keep the previous set transform.
- [x] Every G-buffer material writes motion: the standard, instanced, instance-tree and terrain shaders. Sky and background get camera motion.
- [x] Define the unit: current minus previous position in UV (0 to 1) of the scaled target.
- [x] Tests (read the target back): still camera and objects give 0; an object moved one pixel right between frames gives `1/width` within 1/10 pixel; a camera pan moves static geometry and leaves the value of a co-moving object at 0; a recycled object slot gives 0.

**Done:** The motion target is right for camera, objects, instances and terrain, and costs nothing when `taa` is off.

## Post-implementation code review

Built 2026-12-22. The motion variants are shader files of their own (`gbuffer_motion`, `terrain_motion`, with `ENGINE_MOTION`), not permutation options of the existing ones, so the existing modules keep their bytes and their DXIL; `shader_mint --spirv-only` writes their permutation tables without DXIL. Nothing asks for the target in a shipped picture until the temporal filter; `SceneFrameCompose::motion` asks for it. The draw passes cost nothing without it; the object buffer is always sized for the previous transforms as well (twice the objects and 1025 records). Terrain takes the previous camera only, which a moved render origin keeps right.

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. **Code review (high, commit ba7833b1):** five findings, all fixed with Day 616: `SmaaPass::AddToGraph` without `Prepare` drew nothing (it prepares itself); past 1024 moving sets the overflow record was never written (it is now the identity); the fallback warning said `without` while drawing SMAA (it names what is drawn); a terrain motion pipeline that failed to build hid all terrain (motion is left off instead); a camera cut gave one frame of huge motion (`CutHistory`, and a change of scene starts again).
