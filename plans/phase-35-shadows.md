# Phase 35 — Shadows

**Depends on:** Phase 5 (the deferred renderer and render graph), Phase 8 (settings and the RHI reset), Phase 22 (skinned meshes), Phase 28 (terrain, instances and their culls), Phase 31 (lit particles), Phase 33 (anti-aliasing and GPU
timings) and Phase 34 (the game, whose level is what the phase is judged on).

**Status: in progress (Days 645-666; Day 645 done 2026-12-25).** The design is approved (the user, 2026-12-25).

**Goal:** the sun, spot lights and point lights cast shadows, on every backend, with no code in a program.
**Definition of done:** every kind of geometry the renderer draws casts, except particles and blended surfaces; lit surfaces and lit particles receive; one setting with three presets, on by default, changeable at run time and across a device reset;
the cost targets of the design are met or their misses accepted by the user; the user has played the game with shadows.

## Key deliverables

1. **RHI:** depth bias and depth clamp, in every backend.
2. **The sun:** two to four cascades, still while the camera moves, over a set distance.
3. **Spot and point lights:** one atlas, sizes by importance, six tiles for a point light, a fixed order when it is full.
4. **Kept tiles:** a tile is drawn again only when something in it changed, with the same picture bit for bit.
5. **Casters** the camera does not see; skinned, morphed, cut-out, instanced, tree and terrain geometry.
6. **A fixed soft edge** in three qualities; contact hardening as an optional day.
7. **Switches:** the setting, the distance, a light that casts nothing, an object that casts nothing or only casts; the C API and scripts.

## Days (22, Days 645-666)

645. [Spikes and Phase Setup](phase-35-shadows/day-645-spikes-and-phase-setup.md)
646. [Depth Bias and Depth Clamp in the RHI](phase-35-shadows/day-646-depth-bias-and-clamp.md)
647. [The Settings and the Light's Switch](phase-35-shadows/day-647-settings-and-the-light-switch.md)
648. [Shadow Views](phase-35-shadows/day-648-shadow-views.md)
649. [Casters the Camera Does Not See](phase-35-shadows/day-649-casters.md)
650. [The Depth Pass](phase-35-shadows/day-650-the-depth-pass.md)
651. [Shadows from the Sun](phase-35-shadows/day-651-sun-shadows.md)
652. [Soft Edges and Bias](phase-35-shadows/day-652-filter-and-bias.md)
653. [Skinned, Morphed and Cut-out Casters](phase-35-shadows/day-653-skinned-morphed-and-cutout-casters.md)
654. [Instances, Trees and Terrain](phase-35-shadows/day-654-instances-trees-and-terrain.md)
655. [The Atlas and Spot Lights](phase-35-shadows/day-655-the-atlas-and-spot-lights.md)
656. [Point Lights](phase-35-shadows/day-656-point-lights.md)
657. [Keep Tiles That Did Not Change](phase-35-shadows/day-657-keep-unchanged-tiles.md)
658. [Particles in the Shade](phase-35-shadows/day-658-particles-receive.md)
659. [The C API and Hosts](phase-35-shadows/day-659-the-c-api-and-hosts.md)
660. [On by Default](phase-35-shadows/day-660-on-by-default.md)
661. [The Game](phase-35-shadows/day-661-the-game.md)
662. [Benchmarks and the Budget](phase-35-shadows/day-662-benchmarks-and-budget.md)
663. [Contact Hardening (optional)](phase-35-shadows/day-663-contact-hardening.md)
664. [Windows: Direct3D 12 (the user's PC)](phase-35-shadows/day-664-windows.md)
665. [macOS: Metal (the user's Mac)](phase-35-shadows/day-665-macos.md)
666. [Documentation, Tutorial, Closing Runs and Review](phase-35-shadows/day-666-docs-closing-runs-and-review.md)

**What can be seen when:** the first shadow on Day 651, characters on Day 653, the game's lamps on Day 656, everyone on Day 660.

## Review focus

What a person is most likely to hit, each tested on the day named:

1. Edges that crawl or jump as the camera moves, or as the render origin moves in a large world (Days 648, 652).
2. Speckled surfaces, or shadows that float away from the feet (Day 652).
3. Something behind the camera whose shadow vanishes (Days 649, 653).
4. A line of light at a seam between two faces of a point light (Day 656).
5. A stale shadow: the thing moved and its tile was kept (Day 657).
6. A shadow that disappears in a room with too many lights (Days 655, 657).
7. An old level or an old host that loses or gains something it did not ask for (Days 647, 659).

## Notes

Design and decisions: `docs/superpowers/specs/2026-12-25-shadows-design.md` (all three kinds of light; a fixed soft edge with room for contact hardening; on by default with an opt out: the user's, 2026-12-25).

**Order:** the sun first, because one view per tile and no atlas is the smallest whole path; then every kind of caster on it; then the atlas; then keeping tiles, which needs the full path to compare with. Shaders are proven on Vulkan; Direct3D 12 and
Metal answer `off` until Days 664 and 665.

**Global constraints:** warnings are errors on every platform; no `std`; renderer code calls only the RHI; a new GPU owner is `Recreatable` and keeps its CPU source; shaders are Slang, committed with their minted outputs; public API gets `///` docs the
same day; a changed reference image is explained.

**Left for later:** shadows cast by particles, screen-space contact shadows, ambient occlusion, baked light.
