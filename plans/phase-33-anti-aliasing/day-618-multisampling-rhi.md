# Phase 33 / Day 618 — Multisampling in the RHI: Null and Vulkan

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 611.

Sample counts on textures and pipelines; reads of single samples in shaders. No hardware resolve.

## Tasks

- [ ] `DeviceCaps::sample_counts`: a bit mask of supported counts for both a colour and a depth target (bit 0: 1).
- [ ] `TextureDesc::samples` and `GraphicsPipelineDesc::samples` accept 1, 2, 4, 8 within the caps; a multisampled texture is 2D, one mip, one layer, never `Storage`. `Validate` says which rule failed.
- [ ] Sample-rate shading: a fragment shader that reads `SV_SampleIndex` runs once a sample; the Vulkan device enables `sampleRateShading` and a device without it reports only 1 sample.
- [ ] A rendering pass requires equal sample counts across attachments and pipeline; shader reflection and bind group validation know multisampled textures (`Texture2DMS`).
- [ ] Vulkan and null backends; the Direct3D 12 and Metal backends report only 1 until Days 622 and 623.
- [ ] Transient pool and render graph carry `samples` (the pool key already compares it).
- [ ] Tests: each invalid descriptor's message; a mismatched pass is refused on null and by validation-clean Vulkan; a 4x target drawn with a half-covering triangle and read per sample in compute gives 2 covered and 2 clear samples on an edge texel.

**Done:** Multisampled targets can be drawn and read on Vulkan with validation and synchronization validation clean.

## Post-implementation code review

(To be filled in when the day is done.)
