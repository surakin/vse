# Phase 35 / Day 659 — The C API and Hosts

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 658.

A host gets shadows without a change, and can say no.

## Tasks

- [ ] `engine_light::flags` with `ENGINE_LIGHT_NO_SHADOW`, at the end of the struct; a shorter struct and a zeroed one both cast; `component_get` fills what fits; the ABI minor version and the snapshot.
- [ ] A way to say an entity casts nothing or only casts, for the two object flags.
- [ ] The settings reach surfaces as `renderer.antialiasing` does; `engine_surface_state` counts lights whose shadow was left out.
- [ ] Each surface has its own sun map; the atlas is remade on a rebind from the engine's kept sources.
- [ ] Import: a glTF light casts; nothing in glTF says otherwise.
- [ ] Scripts read and write the light's switch through the component catalogue; `script-api.md` regenerated.
- [ ] Tests: a host with an old struct size; two surfaces with different worlds; a rebind; `host_scene` with shadows on and off.
- [ ] `docs/guide/engine-library.md`.

**Done:** A host built against the old header runs unchanged, and the new one can switch a light's shadow off.
