# Phase 35 / Day 664 — Windows: Direct3D 12 (the user's PC)

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 662 (663 when built).

The DXIL of every new and changed shader is minted here.

## Tasks

- [ ] Mint the DXIL; `shaders_check` and `shader_dxil_test` pass; `ResolveShadows` stops answering `off` for Direct3D 12.
- [ ] Depth bias and clamp of Day 646 run and pass their tests; the comparison sampler and the depth view of the maps under the debug layer.
- [ ] The object index stream with casters and instances past the camera's.
- [ ] MSVC and clang-cl, unity on and off, 0 failed; the phase's tests on Direct3D 12 and Vulkan, plain and asan.
- [ ] Direct3D 12 against the Vulkan references within their tolerance; the demos and the game in a window at every preset.
- [ ] `scripts/test-phase.sh --affected` and the final line recorded.

**Done:** The phase passes on Windows, or what does not is in `KNOWN-ISSUES.md`.
