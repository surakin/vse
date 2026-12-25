# Phase 35 / Day 653 — Skinned, Morphed and Cut-out Casters

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 652.

The characters and the fences.

## Tasks

- [x] Permutations of `shadow.vert` for skinned meshes, with the palettes of Day 649; morphed vertices from the morph pass, which now runs before the shadow passes.
- [x] `shadow.frag` for alpha-tested materials: base colour, texture and vertex colour alpha against the cutoff, with the texture transform and the outside rule of `gbuffer.frag`.
- [x] A material template carries its shadow modules as it does its motion modules; a template without them casts as an opaque mesh, documented.
- [x] Two-sided materials draw both sides; blended materials do not cast.
- [x] Tests: a posed character's shadow matches its silhouette from the light within a bound; the same with the character behind the camera; a cut-out quad's holes let light through; a morph weight moves the shadow.

**Done:** Every mesh the G-buffer draws from an entity casts the shadow of the shape it is drawn with.

## What was built

- `shadow.vert` has the options `SKINNED`, `ALPHA_TEST` and `VERTEX_COLOR` (six modules), and `shadow.frag` discards the holes with `gbuffer.frag`'s alpha rule. Only their SPIR-V is minted (`--spirv-only` until Days 664 and 665).
- `MaterialTemplateDesc::shadow_vertex` and `shadow_fragment_permutations`; `MaterialSystem::ShadowShadersOf` makes the modules when first asked. Options are matched by name. Without modules a material casts as an opaque one.
- `ShadowPass::AddToGraph` takes the G-buffer pass and reads its morphed vertices (`GBufferPass::MorphedVertices`, `MorphedOffset`). `ShadowPassStats` counts `skinned`, `morphed` and `cut_out` in place of `deformed`. A caster whose mesh lacks something its shader reads is refused.
- Pages: `docs/guide/renderer.md` (the depth pass, "The sun's shadows"), `docs/reference/`. Instanced sets and terrain still cast nothing (Day 654).

## Verification

- `tests/rhi/shadow_shapes_gpu_test.cpp`: 16 kinds of caster (skinned, morphed, holes, vertex colors and their mixes, from behind, two-sided). The map holds the depths the G-buffer pass draws from the same place, texel for texel (1e-5), with the caster in view and behind the camera. Also several casters of one kind with their own holes, poses and weights; a template without modules; the lit floor, where holes let the sun through and a pose or a weight moves the shadow; and a device reset.
- `tests/renderer`: refusal of a mesh without a uv, shared pipelines, and `shadow.frag`'s block and bindings against `gbuffer.frag`'s.
- 24 faults planted, 7 of them in the shaders. Three survived at first because every test drew one caster (a morph offset, a material bound once, a position at another offset); tests were added and catch them. A planted fault for matching options by place was no fault as first written; the corrected one is caught. Two change nothing that can be seen: the material left out of the sort key, and a flag that rebuilding a material's variant resets anyway.
- Looked at: the animated robot in `model_viewer`, offscreen, with shadows off and at `high`; its limbs and head shade its body. The game's picture is the same with shadows on, as its level has no sun.
- The first full run found `std_usage_check` failing on a variable named `floor` in Day 652's `shadow_bias_gpu_test.cpp`, which Day 652's scoped run had not covered; renamed here.
- `ran 14920 of 15475 tests (phases: all; flavors: all; display: included; crash tests: excluded; soak: excluded)`: 14741 passed, 6 failed, 173 skipped. The six failures are the two tests of minted DXIL and Metal modules in three flavors, expected until Days 664 and 665 (`KNOWN-ISSUES.md`). Docs `ran 13 of 5892`, all passed. GCC non-unity builds clean; `docgen lint` at zero.

## Post-implementation code review

`/code-review high` on the day's diff: no important findings.
