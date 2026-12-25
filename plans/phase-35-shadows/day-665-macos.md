# Phase 35 / Day 665 — macOS: Metal (the user's Mac)

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 664.

The Metal libraries are minted here.

## Tasks

- [ ] Mint the Metal libraries (`scripts/mint-metallib.sh`); the layout check and `shaders_check` pass; `ResolveShadows` stops answering `off` for Metal.
- [ ] The depth texture type and the comparison of spike 3 hold in the real compiler; a different spelling goes in `target_common.slang` for Metal only, as for multisampled reads.
- [ ] Depth bias and clamp of Day 646 run and pass their tests; `@autoreleasepool` in new entry points.
- [ ] The phase's tests with Metal validation on, plain; the builds the user asks for on the Mac; no `script_demo`.
- [ ] Metal against the Vulkan references within their tolerance; the game in a window. Tile memory: whether the atlas pass, which loads and stores a large target, costs more than its share on this GPU.
- [ ] The runs recorded.

**Done:** The phase passes on the Mac, or what does not is in `KNOWN-ISSUES.md`.
