# Shadows: Design (Phase 35)

2026-12-25. Phase file: `plans/phase-35-shadows.md`. **Status: approved by the user, 2026-12-25.**

## Intent

No light is occluded today: the sun shines through floors and a lamp shines through walls. Phase 35 makes directional, spot and point lights cast shadows, on Vulkan, Direct3D 12 and Metal, on by default, with no code in a program.

**The game decides the scope.** Its level has 15 point lights and no sun, so the usual "cascades for the sun" alone would change nothing in it. Point lights are the hard case (six views each) and the one that matters.

**Goals:** all three kinds of light; every kind of caster the renderer draws; one setting; stable edges while the camera moves; a cost that is bounded and measured; survives a device reset.

**Not goals:** shadows cast by particles or blended surfaces; ambient occlusion; baked shadows or light maps; ray tracing; virtual shadow maps; area lights; coloured shadows through glass; screen-space contact shadows.

## Decided by the user (2026-12-25)

1. **Sun, spot and point lights** all cast in this phase.
2. **A fixed soft edge** (percentage-closer filtering), the filter in one shader function, and **a last optional day for contact hardening** (softer with distance) on the high setting.
3. **On by default, every light casts**; a light can opt out. Tests that compare pictures turn shadows off, so their references stay.

## What exists (read in the code, 2026-12-25)

- Comparison samplers, depth-only pipelines, sampled depth textures and per-pass GPU times exist in all backends.
- **Missing in the RHI:** depth bias and depth clamp (`GraphicsPipelineDesc`; Direct3D 12 sets `DepthClipEnable` to true).
- **A pass renders to layer 0 only**, and a cube texture cannot be a render target.
- `GBufferPass::Prepare` culls, checks, sorts and writes object records for what **the camera** sees. A caster behind the camera has no record, no joint palette and no morphed vertices.
- `InstanceSet`, `InstanceTree` and `TerrainTiles` already cull against any frustum and take the viewer's position separately.
- `LightData` is 48 bytes and names no shadow. Lights are written directional first, then the visible point and spot lights, nearest first.
- Positions on the GPU are relative to a render origin that can move.

## Approaches considered

- **A. Tiles in plain 2D depth textures (chosen).** One texture for the sun's cascades and one atlas for spot lights (one tile) and point lights (six). Each view is a viewport and a scissor. It needs nothing new from the RHI but bias and clamp, and one binding serves every light. Cost: filtering must be kept inside a tile.
- **B. Texture arrays and cube arrays.** Hardware keeps filtering inside a layer or across cube faces. It needs rendering to a layer, cube render targets and cube arrays in four backends, and every light gets the same resolution.
- **C. A screen-space shadow mask per light.** Easy to blur, but one full-screen pass and target per light: too much for 15 lights.
- **D. Stencil volumes.** Hard edges only, and heavy for skinned meshes.

## The frame

```
cull casters -> [morph] -> sun tiles + changed atlas tiles
G-buffer -> lighting (sun compared) -> light volumes (spot and point compared) -> sky -> particles (compared) -> ...
```

The shadow passes are graph passes that share no target with the G-buffer, so they can be recorded in parallel with it.

## The sun

- Two to four cascades between the camera and `renderer.shadow_distance` (default 80 m), split by a blend of logarithmic and even steps (0.7 logarithmic to start with).
- Each cascade is a bounding **sphere** of its part of the view, so its size does not change as the camera turns, and its origin is snapped to whole texels **in world space, from the double-precision render origin**, so edges neither crawl nor jump when the origin moves.
- The near side is depth clamped: a caster between the light and the cascade is flattened onto its near plane and not lost.
- Neighbouring cascades are blended over the last tenth of each; the last one fades out.
- Only the first casting directional light has cascades. Others light without shadows, counted and logged once.
- The map belongs to a rendered view and is transient: two viewports do not share one.

## Spot and point lights: the atlas

- A square depth atlas that lives as long as the renderer's device objects. Tiles are powers of two, 128 texels up to the preset's largest, handed out by a quadtree allocator.
- A light asks for a size from its radius on screen. It changes size only when the wish has moved by more than a quarter past the boundary, so a tile does not flicker between two sizes.
- A spot light uses one tile, a point light six, a face of 90 degrees plus the margin the filter needs. The shader picks the face from the largest axis of the direction and clamps every tap to its tile.
- **When the atlas is full**, sizes are halved from the least important light up; what still does not fit casts no shadow, counted and logged once. Order is by size on screen, then by slot, so it is the same every run.

**Unchanged tiles are kept.** Fifteen point lights are 90 views. A tile is drawn again only when its signature changes: the light's place, cone, radius and tile, and each caster's id, transform, mesh, material and pose or weights version. The signature is compared as values gathered fresh each frame, so nothing has to remember to announce a change. A skinned caster always counts as changed. There is **no** cap that skips a changed tile: a late shadow is a wrong picture. If measurement shows a cap is needed it comes back to the user.

## Casters

- A caster list is built once a frame from the union of the shadow views, with its own records, so an object behind the camera casts. Objects the G-buffer already wrote keep their record and palette.
- Position-only vertex work, no fragment shader for opaque materials; alpha-tested materials run a small one that reads the albedo's alpha. Blended materials do not cast. A material's cull mode is kept.
- Skinned, morphed, vertex-coloured, instanced, tree and terrain geometry all cast. Terrain uses the tiles **the camera** chose where both see them, so a surface does not shadow itself through two levels of detail; trees likewise use the camera's level of detail.
- `ObjectFlags::kNoShadow` (drawn, casts nothing: the weapon held in first person) and `ObjectFlags::kShadowOnly` (casts, not drawn: the player's own body in first person). Matching tags in `engine/scene`.

## Receiving

- `LightData` grows from 48 to 64 bytes with the light's first shadow view and count. A buffer of shadow views (matrix, tile rectangle, texel size, depth range) and the two textures and one comparison sampler join the lighting set.
- One Slang file, `shadow_common.slang`, holds the whole test. Its CPU twin is tested against it, as for the other lighting functions.
- Acne is fought by moving the receiving point along its normal by a texel-sized amount, plus the pipeline's slope bias. Both are constants of the preset, not of each light.
- **Filter:** low, one comparison with bilinear weights; medium, a 3x3 tent; high, a 5x5 tent.
- Surfaces facing away from the light skip the test.
- Lit particles compare at the particle's centre, in the vertex shader: the sun and the point lights they already use.
- Ambient light, sky light and emission are never shadowed.

## Settings

- `renderer.shadows` = `off`, `low`, `medium` (default), `high`; cost `PipelineRebuild`, as for anti-aliasing.
- `renderer.shadow_distance`, 10 to 1000 m, default 80; cost `Dynamic`.

| Preset | Sun | Atlas | Largest tile | Filter | Depth memory (32-bit) |
|---|---|---|---|---|---|
| low | 2 tiles of 1024 | 2048 | 256 | 1 comparison | 24 MiB |
| medium | 3 tiles of 2048 | 4096 | 512 | 3x3 | 128 MiB |
| high | 4 tiles of 2048 | 8192 | 1024 | 5x5 | 320 MiB |

The numbers are a starting point: the spikes and the benchmark day settle them, and whether 16-bit depth (half the memory) is good enough. A device whose texture limit is lower gets the largest atlas it can hold.

## The light's own switch

- `renderer::Light::casts_shadows` and `scene::LightSource::casts_shadows`, both true by default. `light_source` becomes version 3; versions 1 and 2 load with true.
- C API: `engine_light` gains a trailing `flags` with `ENGINE_LIGHT_NO_SHADOW`. **The bit means "no"** because a host zeroes its structs: zero, and a struct too short to have the field, both cast.

## Backends

Shaders are written and proven on Vulkan. Direct3D 12 and Metal resolve to `off`, with one log line, until their days mint the DXIL and the Metal libraries, as in Phase 33.

## Testing

- CPU: splits, snapping, face selection, tile allocation and signatures are pure functions with their own tests.
- GPU: a box over a floor for each kind of light, the lit and shadowed pixels compared with a ray against the box; no acne on a lit plane at grazing angles; no gap at the foot of a wall beyond a stated bound.
- Stability: the camera turns and moves by fractions of a texel, and the origin moves: a static shadow edge does not change by more than a bound.
- The atlas with tiles kept is **the same picture, bit for bit,** as the atlas drawn whole every frame, over a scripted sequence of moves, spawns and removals.
- Off is the picture of today, byte for byte. Every preset switched at run time and across a device reset (`tests/renderer/reset_rig.h`), resource counts unchanged.

## Cost targets

Measured with the engine's own GPU timings, release build, the RTX 3060 the other numbers were taken on, 1920x1080, medium:

- the game's level, standing still: under 0.5 ms of GPU for all shadow passes; in a fight: under 2 ms;
- the comparison added to lighting: under 0.7 ms;
- CPU time to cull, sign and record: under 1 ms in the game.

A missed target is reported to the user with what it would take. It is not quietly rewritten.

## Risks

1. **Point lights in motion.** Skinned enemies near several lamps redraw many tiles. Spike 1 measures it before anything is built.
2. **Metal.** Slang must emit a depth texture type for a comparison; a plain texture may not compile. Spike 3 looks at the generated Metal source on Linux; the proof is the Mac day.
3. **The game gets darker.** Its lamps were tuned while light passed through walls. A day is set aside, and the user judges the result.
4. **Bias.** Acne and detached shadows trade against each other; the tests hold both bounds at once.

## Spike results (Day 645, 2026-12-25)

Throwaway code, not committed. Release build, RTX 3060, 1920x1080, offscreen, temporal anti-aliasing, means of a few hundred frames from the engine's own GPU timings. "Crowd" is the game's `--crowd`; it makes 7 and 102 enemies.

**Starting cost, no shadow code:**

| Program | G-buffer | Lighting | All passes |
|---|---|---|---|
| game, 7 enemies | 0.24 ms | 0.13 ms | 0.60 ms |
| game, 102 enemies | 0.24 ms | 0.13 ms | 0.59 ms |
| `renderer_demo` (540 objects, 300 point lights) | 0.36 ms | 0.59 ms | 1.16 ms |
| `render_features_demo` | 0.98 ms (terrain 0.37 more) | 0.13 ms | 1.77 ms |

**Spike 1, point lights: the 2 ms target holds with room.** 15 lights, 90 tiles of 512, one draw per object and tile (no instancing), 9 comparisons a pixel and light:

| | 7 enemies | 102 enemies |
|---|---|---|
| All 90 tiles every frame, GPU | 0.61 ms | 0.74 ms |
| Only changed tiles, GPU | 0.24 ms | 0.63 ms |
| Tiles that change in a frame (most) | 35 (39) | 63 (74) |
| Draws, all tiles | 488 | 1761 |
| Triangles, all tiles | 1.2 million | 1.7 million |
| CPU, gather + record, one thread | 0.31 ms | 0.67 ms |
| Lighting pass, with the comparison | 0.22 ms | 0.23 ms |

- No cap on changed tiles is needed. The comparison adds about 0.09 ms seen from above; in first person the lighting pass is 0.39 ms with it (not measured without).
- **The game never stands still:** of the 35 tiles, 27 change because something rigid moves, before any skinned character is counted. Which objects those are was not looked at; Day 657 does.
- 90 tiles of 512 do not fit the medium atlas (4096 holds 64), so some of the game's lights get a smaller tile on medium. Day 662 settles the sizes with that in view.

**Spike 2, depth format: 16-bit is good enough.** Lamps (near 0.05 m, their radius as far), and one 80 m sun tile of 2048 over a 160 m depth range, each with a receiver offset of two texels along the normal:

| | 32-bit | 16-bit |
|---|---|---|
| 90 lamp tiles, GPU | 0.61 ms | 0.50 ms |
| Sun tile, 524 objects, GPU | 0.099 ms | 0.088 ms |
| Atlas of 4096 | 64 MiB | 32 MiB |

The pictures look the same side by side, with no acne in either; a small number of pixels differ on shadow edges, by up to 16% in first person. The RHI has no 16-bit depth format, so Day 650 adds one. The pictures did not include a surface at a grazing angle 14 m from a lamp, the worst case for 16 bits; the tests of Days 652 and 656 do.

**Spike 3, the shader: declare the map `DepthTexture2D`.** With it `slangc` 2026.18.2 writes `depth2d<float>` and `sample_compare(..., level(0))` for Metal, a depth image for SPIR-V, and a plain `Texture2D` in HLSL. With `Texture2D` the SPIR-V also works, but the Metal source keeps a `texture2d` and reinterprets it through a pointer cast, which is not to be relied on. The Metal compiler itself has not seen it: Day 665.

**Also learned:** the RHI cannot clear part of a target. A kept atlas clears a tile by drawing a triangle at depth 1 with the comparison `Always` inside the tile's scissor (Day 650).
