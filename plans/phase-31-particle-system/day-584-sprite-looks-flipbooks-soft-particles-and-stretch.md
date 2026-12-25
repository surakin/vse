# Phase 31 / Day 584 — Sprite Looks: Flipbooks, Soft Particles and Velocity Stretch

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Day 582.

What makes a puff of smoke look like smoke.

## Tasks

- [x] A sprite texture per emitter (a `GpuTexture` by asset id, bound through the material-style layout, never a cached handle) with a flipbook: a grid of frames, the frame chosen by age (looping or once), with the optional blend between two frames; the texture asset needs nothing new (the existing `.tex.src`).
- [x] Soft particles: the fragment shader reads the scene depth and fades the alpha by the distance between the particle and the surface behind it (a per-emitter fade distance), avoiding the hard intersection line; the depth is sampled as a texture, so the render graph reads it as `Sampled` and not as the read-only attachment in the same pass (the spike of Day 569 records the barrier and the single-pass option on each backend).
- [x] Velocity stretch: a billboard stretched along the screen-space projection of its velocity by a factor and a limit (sparks, rain), and the "stretched billboard" off by default; the alignment modes billboard (camera), horizontal and vertical (world axes), and velocity.
- [x] A tint and an intensity (HDR above 1) for emissive effects, applied after the gradient; refraction and distortion are the feature-parity project's.
- [x] Tests: a golden image per feature (a flipbook of four tiles at known ages, soft against hard on an intersecting plane, a stretched spark), the frame index function is exact for the age (a table test), the soft fade is zero at contact and one at the fade distance (read back).
- [x] Guide: "Looks" with the settings and a picture of each.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Flipbook, soft-particle, stretch and alignment settings draw as described, to golden images.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 7 findings, 6 fixed, 1 declined.

- **Fixed (important):** the fragment shader discarded before its implicit-derivative sprite samples, which leaves the quad's derivatives undefined for a mipmapped sprite. The samples now come first.
- **Fixed (nit):** `Validate` bounded the tint and the intensity apart, so their product could overflow a half float; the product is now bounded at 60000 (test "Validate refuses what is out of range"). `FlipbookAt` divided by a zero field of a hand-built flipbook; a field below 1 now counts as 1 (test "a flipbook with a zero field is read as 1"). The default `stretch_limit` of `GpuLookStyle` is the look's 4. The unused curve include of `particle_look.h` is gone.
- **Fixed (pre-existing comment):** the vertex shader named a `ParticleCorner` twin that does not exist; it now names the test's `ModelQuad`.
- **Declined:** none of substance; the review's tracking finding (STATUS, day file, KNOWN-ISSUES) is this update.

Runs: plain `ran 1351 of 5522 tests (phases: 3 4 5 22 31; flavors: plain; ...)`, asan `ran 1234 of 4579`, tsan `ran 928 of 4184` (GPU cases excluded), `-L docs` 13 of 13, 0 failed (reduced); GCC non-unity clean. The particle blob record is 924 bytes and the asset type's version is 2 (a blob written before is refused).
