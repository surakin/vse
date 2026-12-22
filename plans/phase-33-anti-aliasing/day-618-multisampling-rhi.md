# Phase 33 / Day 618 — Multisampling in the RHI: Null and Vulkan

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 611.

Sample counts on textures and pipelines; reads of single samples in shaders. No hardware resolve.

## Tasks

- [x] `DeviceCaps::sample_counts`: a bit mask of supported counts for both a colour and a depth target (bit 0: 1).
- [x] `TextureDesc::samples` and `GraphicsPipelineDesc::samples` accept 1, 2, 4, 8 within the caps; a multisampled texture is 2D, one mip, one layer, never `Storage`. `Validate` says which rule failed.
- [x] Sample-rate shading: a fragment shader that reads `SV_SampleIndex` runs once a sample; the Vulkan device enables `sampleRateShading` and a device without it reports only 1 sample.
- [x] A rendering pass requires equal sample counts across attachments and pipeline; shader reflection and bind group validation know multisampled textures (`Texture2DMS`).
- [x] Vulkan and null backends; the Direct3D 12 and Metal backends report only 1 until Days 622 and 623.
- [x] Transient pool and render graph carry `samples` (the pool key already compares it).
- [x] Tests: each invalid descriptor's message; a mismatched pass is refused on null and by validation-clean Vulkan; a 4x target drawn with a half-covering triangle and read per sample in compute gives 2 covered and 2 clear samples on an edge texel.

**Done:** Multisampled targets can be drawn and read on Vulkan with validation and synchronization validation clean.

## Post-implementation code review

Built 2026-12-22. `DeviceCaps::sample_counts` is a mask of the counts themselves. A sampled binding says `multisampled`; no runtime code reflects a shader's texture shapes, so that flag is what validation knows. The mismatched pass is tested on the null backend only: on Vulkan it is the validation layer's to report, and no test provokes it. Also fixed, from the Day 617 review: the two tests that compare pictures across frames set the filter off; C API surfaces got the program default joint palette (48 MiB each) and are back to a fixed 2048 matrices; history images were made before motion was known to be available; the compose hook's picture started a new history when its texture was remade; the setting's doc named the old default; the temporal pass kept a pointer into the view (now a shared flag).

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. Code review: see Day 620.
