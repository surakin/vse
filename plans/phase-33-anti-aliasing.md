# Phase 33 — Anti-Aliasing

**Depends on:** Phase 5 (the deferred renderer and render graph), Phase 8 (run-time settings and RHI reset), Phase 11 (settings), Phases 13 and 21 (the Direct3D 12 and Metal backends), Phase 31 (particles, which blend against the
scene's depth) and Phase 32 (the application loop, which every demo draws through).

**Status: complete (2026-12-22, Days 609-624).** Open items are in `KNOWN-ISSUES.md`.

**Goal:** the renderer has no anti-aliasing. Add all four kinds (the user, 2026-12-22): a post-process filter, supersampling through the render scale, temporal anti-aliasing and multisampling, on every backend, chosen
by settings and changeable at run time.
**Definition of done:** each of the four works on Vulkan, Direct3D 12 and Metal, can be switched while a program runs and survives a device reset; the demos use it through the renderer with no code of their own; reference
images cover each.

## Key deliverables

1. **Post-process filter (SMAA):** a pass after tone mapping, before the overlay, so text and UI are not filtered.
2. **Render scale:** the `render_scale` setting (0.25 to 2) is declared but nothing reads it. The scene targets follow it and the image is resolved to the window's size; above 1 it is supersampling.
3. **Temporal anti-aliasing:** projection jitter, per-pixel motion vectors (camera, moving, instanced and skinned objects; what particles and transparent surfaces write is to decide), a history image with rejection, and a reset
   of the history on a camera cut, a resize and a device reset.
4. **Multisampling:** sample counts in the RHI and its three backends (the engine resolves in its own shaders), multisampled G-buffer targets, per-sample lighting (on every sample: Day 609 measured that finding the edge pixels does not pay), and what reads the scene's depth (soft particles, the sky).
5. One setting, `renderer.antialiasing`, that picks one method (`off`, `smaa`, `taa`, `msaa2x`, `msaa4x`, `msaa8x`); the render scale works with any of them.
6. Benchmarks of each method's frame cost and memory, reference images, and the closing documentation.
7. GPU timestamp queries in the RHI and per-pass times from the renderer (added 2026-12-22, the user's decision).

## Days

609. [Spikes and Phase Setup](phase-33-anti-aliasing/day-609-spikes-and-phase-setup.md)
610. [GPU Timestamp Queries](phase-33-anti-aliasing/day-610-gpu-timestamp-queries.md)
611. [The Settings and the Render Scale](phase-33-anti-aliasing/day-611-settings-and-render-scale.md)
612. [SMAA Lookup Tables](phase-33-anti-aliasing/day-612-smaa-lookup-tables.md)
613. [SMAA Passes](phase-33-anti-aliasing/day-613-smaa-passes.md)
614. [Motion Vectors: Camera, Objects, Instances](phase-33-anti-aliasing/day-614-motion-vectors-camera-and-objects.md)
615. [Motion Vectors: Skinned Objects and the Particle Mask](phase-33-anti-aliasing/day-615-motion-vectors-skinned-and-particles.md)
616. [The Temporal Resolve](phase-33-anti-aliasing/day-616-temporal-resolve.md)
617. [Temporal Tuning and the Default](phase-33-anti-aliasing/day-617-temporal-tuning-and-default.md)
618. [Multisampling in the RHI: Null and Vulkan](phase-33-anti-aliasing/day-618-multisampling-rhi.md)
619. [Multisampled G-Buffer and Lighting](phase-33-anti-aliasing/day-619-multisampled-gbuffer-and-lighting.md)
620. [Sky, Particles, Terrain and Debug Drawing](phase-33-anti-aliasing/day-620-multisampled-sky-particles-and-debug.md)
621. [Demos, the C API and Benchmarks](phase-33-anti-aliasing/day-621-demos-c-api-and-benchmarks.md)
622. [Windows: Direct3D 12 (the user's PC)](phase-33-anti-aliasing/day-622-windows.md)
623. [macOS: Metal (the user's Mac)](phase-33-anti-aliasing/day-623-macos.md)
624. [Documentation, Tutorial, Closing Runs and Review](phase-33-anti-aliasing/day-624-docs-closing-runs-and-review.md)

## Review focus

What a person using this is most likely to hit, each tested on the day named:

1. A camera that teleports or switches views smears the old picture over the new one: `CutHistory` (Day 616), demos (Day 621).
2. Two viewports, or two C API surfaces, sharing one history (Days 616, 621).
3. A device or a shader set without a capability (samples, five colour targets, D3D12 or Metal before its day): the method falls back and says so, never a black frame (Days 611, 614, 619).
4. Changing method or scale while running, or resizing, with a history or multisampled targets alive (Days 611, 613, 616, 620).
5. A very small window at scale 0.25, or a large one at scale 2 past the device's texture limit (Day 611).

## Notes

Design and decisions: `docs/superpowers/specs/2026-12-22-anti-aliasing-design.md` (SMAA only; one method at a time; temporal by default, picture tests keep it off; no temporal upscaler, room left for one; all the user's, 2026-12-22).

**Global constraints:** warnings are errors on every platform; no `std`; renderer code calls only the RHI; a new GPU owner is `Recreatable` and keeps its CPU source; shaders are Slang, committed with their minted outputs; public API gets `///` docs the same day; a changed reference image is explained.

**Order:** shaders are proven on Vulkan first; Direct3D 12 and Metal resolve to `off` until Days 622 and 623.
