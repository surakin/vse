# Future project: shadow rendering

**Not scheduled, not a phase** (the user, 2026-12-25).

The renderer casts no shadows: nothing draws a shadow map and no light is occluded (the render graph guide's `shadow` pass is an example of a graph, not a feature).

To be settled when it is scheduled:

- **Which lights** cast them (the sun, spot lights, point lights) and the technique for each (cascaded maps for the sun is the usual one).
- **What casts and receives:** meshes, skinned meshes, instance sets, terrain, particles (lit particles see none today, `KNOWN-ISSUES.md`).
- **Cost and settings:** resolution and quality as render settings, rebuilt on a reset like every owner of device objects, and the same on Vulkan, Direct3D 12 and Metal.
