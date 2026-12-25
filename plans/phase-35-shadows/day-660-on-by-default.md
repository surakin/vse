# Phase 35 / Day 660 — On by Default

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 659.

Turn it on for everyone and keep the pictures the tests compare.

## Tasks

- [ ] `renderer.shadows` defaults to `medium`.
- [ ] Every test that compares pixels, goldens or hashes of a picture says `renderer.shadows=off` explicitly (command line, settings, `plain_pictures.h`), never through a default for tests only; the list goes in this file. No committed reference changes.
- [ ] New references with shadows for one scene per kind of light, on Vulkan.
- [ ] Every demo looked at in a window with each preset: `renderer_demo`, `render_features_demo`, `physics_demo`, `navigation_demo`, `script_demo`, `particles_demo`, `model_viewer`. What was tuned is written down.
- [ ] Presets, distance and method of anti-aliasing changed while running; resize; reset; validation silent.
- [ ] The settings screen shows the two settings (`listsettings.golden`).

**Done:** Shadows are on everywhere, and the whole Vulkan suite of pictures passes with its old references.
