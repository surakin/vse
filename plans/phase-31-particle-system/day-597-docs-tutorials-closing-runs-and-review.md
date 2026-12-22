# Phase 31 / Day 597 — Docs, Tutorials, Closing Runs and the Phase Review

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 569-596.

Close the phase.

## Tasks

- [x] Tutorials and the mental-model introduction (CLAUDE.md: they wait for the phase's last day): "Your First Effect" (write an emitter, mint it, play it from an entity), "Fire, Smoke and Sparks" (looks, forces, sub-emitters, lit and emissive), "Rain That Splashes" (collision, the height field, sub-emitters, the cost of a million particles), "Which Simulator Runs" (the GPU default, the CPU fallback, the switch, what each guarantees); compiling samples tagged `cpp compile run standalone` that link the module (the sample link list gains `particles`); the troubleshooting table; glossary terms (emitter, particle, ring buffer, fixed step, replay, billboard, flipbook, soft particle, sub-emitter, ribbon, sort, overdraw, simulator); `find-your-way.md`; the tutorials README.
- [x] `PLAN.md` (roadmap row to complete, the progress log, the assumption of Day 569), `CLAUDE.md` (a bullet: "Particles are one description with a CPU reference and a GPU default; do not add a third path or a private particle loop"), `ARCHITECTURE.md`, `BUILD.md`, `STATUS.md`, `KNOWN-ISSUES.md`, `tests/module_map.txt` and `tools/module_deps_check/modules.txt` for any new target, the memory notes: all current.
- [x] **The phase's last day runs the whole suite in every flavor:** `scripts/test-phase.sh --all --flavor all`, `scripts/test-phase.sh --all -L docs` and the demo (`particles_demo`, in a window with validation on Wayland and X11, 1,000 frames, with `--simulation gpu` and `--simulation cpu`) on Linux; the Windows and macOS runs are Days 594 and 595's; record every `ran X of Y` line here.
- [x] **The end-of-phase review is uncapped (CLAUDE.md):** `/code-review high --max-findings all` over the whole phase's diff (from the commit before Day 569 to the working tree), with extra scrutiny on the ring buffers' index arithmetic and the live window, the GPU buffer owners across a reset and the replay, the untrusted blob parsing, the spawn-record layout shared between C++ and Slang, the indirect-command argument structs, the sub-emitter bounds, the thread-count equality and the hostile-script limits; verify, fix with a regression test shown to fail without the fix, or decline each finding with a reason; record the count and the outcome below.
- [x] `CURRENT_PHASE` stays 31 until the next phase's first day changes it (Phase 32, the application loop); the Phase 34 plan is amended: the demo's effects use `engine/particles` and its day files get the entry points.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Phase 31 is documented, the whole suite passes in every flavor on Linux, the Windows and macOS days are recorded and the uncapped review's findings are resolved.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- Written 2026-12-19 with the phase plan; the user's decision (the GPU preferred, the CPU as the fallback) is in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

**The phase review** (`/code-review high --max-findings all`, `5641ef5e..HEAD`): 10 findings (9 important, 1 nit), all fixed. Each with a test was seen failing before its fix.

1. The blob reader allowed three curves an emitter; the writer pools five, so a large effect it wrote could not be opened. Fixed.
2. `ParticleSystem::Remake` forgot that the system had added the entity's `SpatialBounds`. Fixed.
3. A surface that turned to another world left the old world culled by its last camera. Fixed (`ClearView`; test in `host_particles.c`).
4. A sub-emitter spawn that lost its probability roll marked the slot dead on the GPU, killing the particle there (15 of 32 alive where 32 should be). Fixed in the Slang; SPIR-V re-minted.
5. A child given a longer lifetime was called empty after its old one. Fixed.
6. A burst on a child whose parent was gone dropped the particles it had. Fixed.
7. A new scale or priority made the emitters again and replayed them. They are now applied in place (`ParticleWorld::SetPriority`, `SetParameter`).
8. `CatchUp` discarded `Finished`. Fixed.
9. The C API reported no emitters and no particles for an effect out of sight, and `OK` where a GPU effect must be `UNSUPPORTED`. Fixed (`ParticleSystem::Emitters`).
10. (nit) Stale comments on indirect draws and on sub-emitters in blobs. Fixed.

**The day review** (`/code-review high` of the day's diff): 6 findings.

1. DXIL and Metal libraries of `particles_sim.comp` are stale after fix 4. Not fixable on Linux (no DXC, no Mac): recorded in `KNOWN-ISSUES.md` for the PC and the Mac.
2. Fix 8 made an effect that had finished report it again when made again with its age. Fixed (`CatchUp`'s `report_finish`).
3. A burst on an orphaned child on its last counted step counted nothing. Fixed.
4. A lowered scale shrank the culling box under particles born larger. Fixed: the box stays for the longest lifetime.
5. (nit) `STATUS.md` and this file were not yet updated. Done.
6. (nit) The fire tutorial's goal and text source did not match its code. Fixed.

**Runs.** Linux, NVIDIA RTX 3060, on the final code.

- `scripts/test-phase.sh --all --flavor all --display`: `ran 14516 of 14516 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 845 s` (14317 passed, 192 skipped, 7 failed).
- The 7 failures: `Every minted DXIL module ...` and `Every minted Metal library ...` in plain, asan and tsan (6: `particles_sim.comp` changed and only its SPIR-V can be minted here), and `renderer_demo_crash_after_reset` (failing before this phase's last day, `KNOWN-ISSUES.md`). **The Done condition's "the whole suite passes" is therefore not met until the PC and the Mac re-mint.**
- `scripts/test-phase.sh --all -L docs`: `ran 13 of 5617 tests (phases: all; flavors: plain; display: included; crash tests: included; soak: included) in 18 s`, 13 passed.
- `particles_demo --impact --frames 1000` with `renderer.validation` and `renderer.sync_validation`, on Wayland and X11, `--simulation gpu` and `cpu`: 4 runs, all exit 0, no validation message or error (GPU: 9 emitters on the GPU and 2 on the CPU; CPU: 11 on the CPU). The task's "demo" runs; the Windows and macOS demo tests have not been run.
- `build/vse-gcc-nounity` (GCC, unity off) builds with 0 failed on the final code, and `scripts/format.sh --check` passes.

**Afterwards.** The PC re-minted the DXIL (2026-12-22) and the Mac the Metal library (2026-12-23). On Linux the staleness and GPU particle tests then passed in every flavor: `ran 36 of 14516 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 71 s`, 36 passed. The full suite was not repeated; `renderer_demo_crash_after_reset` stays listed in `KNOWN-ISSUES.md`.
