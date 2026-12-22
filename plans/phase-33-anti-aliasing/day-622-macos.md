# Phase 33 / Day 622 — macOS: Metal (the user's Mac)

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 621.

The metallib files are minted here, and Metal gains sample counts.

## Tasks

- [ ] Mint the Metal libraries of every new and changed shader (`scripts/mint-metallib.sh`); `shader_mint`'s layout check and `shaders_check` pass.
- [ ] Metal: `supportsTextureSampleCount`, `MTLTextureType2DMultisample`, pipeline `rasterSampleCount`, `@autoreleasepool` in each entry point.
- [ ] Both architectures, unity; the phase's tests and demos under all six methods (8x falls back where the GPU lacks it) with Metal validation on; no `script_demo`.
- [ ] Metal reference images.
- [ ] Record the runs.

**Done:** The phase passes on the Mac, or what does not is in `KNOWN-ISSUES.md`.

## Post-implementation code review

(To be filled in when the day is done.)
