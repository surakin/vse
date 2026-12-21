# Phase 31 / Day 585 — Mesh Particles

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572, 582, 584, Phase 28 (the instance path).

Another way to draw a particle: a small mesh.

## Tasks

- [x] Mesh particles: an emitter names a mesh asset and a material; the particle's position, rotation, scale and colour become an instance of that mesh drawn through the instanced path of Phase 28 (the pass reads the particle buffer in the instance vertex shader, so there is no per-particle CPU work on the GPU path; the CPU path writes the instance buffer as the pass's upload); lit by the G-buffer path or drawn forward, the spec of Day 569 decides (the default: a forward draw in the same pass with the emitter's colour, unlit, as an option).
- [x] Tests: a mesh-particle picture equal to the same set drawn as a Phase 28 instance set (within the golden tolerance); both simulators; reset.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Particles may draw as meshes on both simulators.

## Notes

- Written 2026-12-19 with the phase plan; split on 2026-12-21 at the user's word (the ribbon trails are Day 586); the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 6 findings, 5 fixed, 1 explained.

- **Fixed (important):** the pass recorded `GpuMesh::RecordPrepare` once per draw, so two emitters on one mesh (or the G-buffer pass and a mesh emitter) recorded the same upload-to-vertex barriers twice. The pass no longer records the barriers: the host prepares a mesh as for the G-buffer (`RecordPrepare`, `MarkReady` after the submit) and a mesh that is not ready is skipped (test "two emitters share one mesh, and a mesh that was never prepared is not drawn"; the test fixtures prepare their cube the way a host does).
- **Fixed (nit):** the table of mesh pipeline sets (one per vertex stride and attribute offsets) holds eight and logs once when it is full or a pipeline cannot be made, instead of dropping the draw silently; `Record` checks the mesh's layout against the set it was prepared with and skips the draw if the mesh was made again with another layout between `Prepare` and `Record`; the `ParticleDraw::mesh` comment states the `MarkReady` contract; the generated includes are in order and the new shader files are added with the commit.
- **Explained (not a defect of this day):** the review saw `EXPECTED_FORMAT_VERSION` in `tests/engine_library/host_import.c` change in this diff and found no asset-type change in it. The cause is Day 584's: the particles asset type went from version 1 to 2, which moves the import format fingerprint; Day 584's scoped runs did not select that test (this day's `build.conf` edit made `--affected` run everything, which found it). The constant is now `0x9b19b0eb41c02e83`; the three flavors of `engine_c_import` pass.

Runs: see STATUS.md (the whole suite in every flavor, because the shader build file changed).
