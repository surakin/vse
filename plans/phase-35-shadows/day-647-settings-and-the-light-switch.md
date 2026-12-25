# Phase 35 / Day 647 — The Settings and the Light's Switch

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 646.

Everything a program can say about shadows, before anything draws one.

## Tasks

- [ ] `renderer.shadows` (`off`, `low`, `medium`, `high`; `PipelineRebuild`) and `renderer.shadow_distance` (10 to 1000, default 80; `Dynamic`). The default stays `off` until Day 660.
- [ ] A preset table (tile sizes, cascade count, filter, bias) in one place, with `ResolveShadows(requested, caps)`: a backend without the shaders gives `off`, a small texture limit gives a smaller atlas, each logged once.
- [ ] `Light::casts_shadows` and `scene::LightSource::casts_shadows`, default true. `light_source` version 3 with the upgrade from 1 and 2; the render sync copies it.
- [ ] `ObjectFlags::kNoShadow` and `kShadowOnly`, the `scene` tags `NoShadow` and `ShadowOnly`, and the sync for them. `RenderScene::Cull` leaves shadow-only objects out.
- [ ] Tests: levels of versions 1 and 2 load with the switch on; the flags follow the tags on, off and on destroy; the settings parse, refuse and report their cost.
- [ ] Reference, `docs/guide/render-settings.md`, `ecs.md`.

**Done:** The settings and switches exist, are stored and synced, and change no picture.
