# Phase 33 / Day 622 — Windows: Direct3D 12 (the user's PC)

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 621.

The DXIL of every new shader is minted here, and Direct3D 12 gains sample counts.

## Tasks

- [ ] Mint DXIL for every new and changed shader; `shaders_check` passes.
- [ ] Direct3D 12: `sample_counts` from `CheckFeatureSupport`, multisampled textures, views and pipelines.
- [ ] Direct3D 12 timestamp queries (Day 610's interface): a query heap, `ResolveQueryData` into a readback buffer, the timestamp frequency.
- [ ] Build MSVC and clang-cl, unity on and off; the phase's tests and demos on Direct3D 12 and Vulkan under all six methods, debug layer clean.
- [ ] Direct3D 12 reference images; the Vulkan references compared.
- [ ] Record the runs; also Phase 32's waiting full run (`KNOWN-ISSUES.md`).

**Done:** The phase passes on Windows, or what does not is in `KNOWN-ISSUES.md`.

## Post-implementation code review

(To be filled in when the day is done.)
