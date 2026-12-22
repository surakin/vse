# Phase 33 / Day 613 — Motion Vectors: Camera, Objects, Instances

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 610.

Motion is per drawn frame, not per tick: the previous frame's position of each surface, without jitter.

## Tasks

- [ ] A fifth G-buffer target `gbuffer_motion` (`RG16_Float`) as a shader permutation, present only when a pass asks for it; `taa` needs `max_color_attachments >= 5`, else it resolves to `smaa`.
- [ ] `FrameData` gains the previous unjittered view-projection (update its size assertion and every shader that declares it).
- [ ] `RenderScene` keeps each live object's transform of the previous drawn frame: a new, re-added or snapped object has none (zero motion). Instanced sets keep the previous set transform.
- [ ] Every G-buffer material writes motion: the standard, instanced, instance-tree and terrain shaders. Sky and background get camera motion.
- [ ] Define the unit: current minus previous position in UV (0 to 1) of the scaled target.
- [ ] Tests (read the target back): still camera and objects give 0; an object moved one pixel right between frames gives `1/width` within 1/10 pixel; a camera pan moves static geometry and leaves the value of a co-moving object at 0; a recycled object slot gives 0.

**Done:** The motion target is right for camera, objects, instances and terrain, and costs nothing when `taa` is off.

## Post-implementation code review

(To be filled in when the day is done.)
