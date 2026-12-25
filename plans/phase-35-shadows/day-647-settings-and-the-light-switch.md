# Phase 35 / Day 647 — The Settings and the Light's Switch

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 646.

Everything a program can say about shadows, before anything draws one.

## Tasks

- [x] `renderer.shadows` (`off`, `low`, `medium`, `high`; `PipelineRebuild`) and `renderer.shadow_distance` (10 to 1000, default 80; `Dynamic`). The default stays `off` until Day 660.
- [x] A preset table (tile sizes, cascade count, filter, bias) in one place, with `ResolveShadows(requested, caps)`: a backend without the shaders gives `off`, a small texture limit gives a smaller atlas, each logged once.
- [x] `Light::casts_shadows` and `scene::LightSource::casts_shadows`, default true. `light_source` version 3 with the upgrade from 1 and 2; the render sync copies it.
- [x] `ObjectFlags::kNoShadow` and `kShadowOnly`, the `scene` tags `NoShadow` and `ShadowOnly`, and the sync for them. `RenderScene::Cull` leaves shadow-only objects out.
- [x] Tests: levels of versions 1 and 2 load with the switch on; the flags follow the tags on, off and on destroy; the settings parse, refuse and report their cost.
- [x] Reference, `docs/guide/render-settings.md`, `ecs.md`.

**Done:** The settings and switches exist, are stored and synced, and change no picture.

## Record (2026-12-25, Linux)

- `engine/renderer/shadows.*` holds the presets and `ResolveShadows`; the scene frame logs a fallback when the setting changes. `ObjectFlags::kNotDrawn` is what the drawing paths test (`kHidden` or `kShadowOnly`). The tags are stored as `no_shadow` and `shadow_only`. New in the ECS: `SystemContext::Has<T>(entity)`, since a tag has no value to peek at.
- Both settings are `mechanism_only` until Day 651, which has a task for it.
- No picture changes: `renderer_demo --screenshot` with `renderer.shadows` off and high gives the same bytes.
- Affected tests, plain: `ran 1704 of 5829 tests (phases: 3 4 5 6 15 17 18 19 35; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 85 s`, 1667 passed, 35 skipped (database fixtures and an optimized-build benchmark), 2 failed (documentation lint: two missing doc comments), fixed; then `--all -L docs` 13 of 13, and the gates, settings, golden and screenshot tests 199 of 199. GCC with `--unity=off` builds clean.
- Pages touched: `docs/guide/render-settings.md`, `ecs.md`, `scripting.md`, `docs/reference/`.
- Sanitizers (run the same evening, after the commit, by test program): the ECS and scene tests and the shadow tests pass under asan and tsan. The 13 scene cases that draw were skipped under tsan (`ENGINE_RHI_GPU=llvmpipe`); on the real GPU driver they stop inside ThreadSanitizer, the known issue of Phase 17 Day 235.

## Post-implementation code review

`/code-review high` on the day's diff: no important issues.
