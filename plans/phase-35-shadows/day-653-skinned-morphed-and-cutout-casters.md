# Phase 35 / Day 653 — Skinned, Morphed and Cut-out Casters

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 652.

The characters and the fences.

## Tasks

- [ ] Permutations of `shadow.vert` for skinned meshes, with the palettes of Day 649; morphed vertices from the morph pass, which now runs before the shadow passes.
- [ ] `shadow.frag` for alpha-tested materials: base colour, texture and vertex colour alpha against the cutoff, with the texture transform and the outside rule of `gbuffer.frag`.
- [ ] A material template carries its shadow modules as it does its motion modules; a template without them casts as an opaque mesh, documented.
- [ ] Two-sided materials draw both sides; blended materials do not cast.
- [ ] Tests: a posed character's shadow matches its silhouette from the light within a bound; the same with the character behind the camera; a cut-out quad's holes let light through; a morph weight moves the shadow.

**Done:** Every mesh the G-buffer draws from an entity casts the shadow of the shape it is drawn with.
