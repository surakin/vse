# Phase 33 / Day 620 — Sky, Particles, Terrain and Debug Drawing

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 619.

Everything else that draws into these targets takes the sample count.

## Tasks

- [x] Sky pass at N samples (edges against the sky resolve).
- [x] Particle pass (sprites, lit, meshes, trails, debug): pipelines take the accumulation's sample count; depth test and soft fade read sample 0 (documented).
- [x] Physics, navigation and particle debug lines and any other `after_lighting` user: the hook is told the sample count.
- [x] The G-buffer debug view shows sample 0.
- [x] Tests: geometry edges against the sky are intermediate; particles draw at 4x with validation clean; switch across all six methods and `render_scale` 0.5, 1 and 2, with a device reset between, resource counts unchanged; `msaa` with a null device limited to 1 sample falls back to `smaa`.
- [x] Reference images for `msaa4x`.

**Done:** Every demo runs under every method on Vulkan with validation clean.

## Post-implementation code review

Built 2026-12-22 with Day 619. Particle pipelines are rebuilt when the targets' sample count changes; their depth test and soft fade read sample 0; they write no reactive mask under multisampling. The only after_lighting users that draw are the particle pass's (engine library surfaces, particles_demo, particles_bench): no debug line pass draws into these targets. Deviations: the G-buffer debug view renders with one sample a pixel instead of showing sample 0; the fallback from a 1-sample device to smaa is tested on the capability resolution, not through a null device; the msaa4x reference picture is particles_demo's (night_msaa4x.ppm).

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. Code review: see Day 620.

**Review of the Days 619-620 commit (2026-12-22), six findings, five fixed with the code and one a typo:** a reset onto a GPU without the drawn sample count failed (the particle pass kept the count; now it starts again at 1, with a null-device test); a program driving `GBufferPass` with motion history and samples got five-target pipelines for a four-target pass; particle pipelines that failed to build after a count change were bound (the pass is now skipped); the material pipeline cache of 256 could fill when cycling methods (default now 1280); `SetExtraTargetUsage` did not say that multisampled targets leave the flags out; a duplicate input in `shaders/build.conf`. Noted by the reviewer and documented, not changed: multisampled particles test depth against the first sample only.

**The deferred test run (Days 610-620).** The first full run failed 17 of 14714 tests. Fixed: three particle reference pictures recorded at full size instead of the reduced 120 x 67; a test shader needing `drawParameters`; two test bugs (a command list made before `BeginFrame`; a device host that did not tell the registry); two tests comparing frames under the temporal filter (the application screenshot, the C acceptance scene) now set it off; `shaders_check` expecting DXIL from the SPIR-V-only permutation tables; no `flavors 33` line and no module-map line for `tools/asset_mcp` (committed to `main` during the day); and the 100-reset soak, whose last five readings landed on a passing step of about 14 MiB (400 resets show no growth; the late window is now 20 readings).

After those fixes (2026-12-22, Linux): `ran 14717 of 14717 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 562 s`, 14524 passed, 192 skipped, 1 failed: an X11 clipboard test of Phase 15 that passed 5 of 5 alone (`KNOWN-ISSUES.md`). `--all -L docs`: 13 of 13. GCC non-unity builds clean.
