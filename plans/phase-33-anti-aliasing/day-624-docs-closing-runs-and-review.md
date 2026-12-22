# Phase 33 / Day 624 — Documentation, Tutorial, Closing Runs and Review

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 623.

Close the phase.

## Tasks

- [x] A guide page `docs/guide/antialiasing.md` (what each method costs and fixes, choosing one, cameras that jump) and a tutorial with compiling samples; glossary, "I want to" and indexes.
- [x] Reference regenerated; `docgen lint` at zero; `scripts/test-phase.sh --all -L docs`.
- [x] `scripts/test-phase.sh --all --flavor all`, with the final line recorded.
- [x] The uncapped end-of-phase review (`/code-review high --max-findings all`) over the phase's whole diff, with the range named.
- [x] `PLAN.md`, the phase file, `STATUS.md` and `KNOWN-ISSUES.md` updated.

**Done:** The full run and the review are recorded.

## Post-implementation code review

Done 2026-12-22 on Linux.

- **Documentation:** `docs/guide/antialiasing.md`, `docs/tutorials/smoothing-the-edges.md` (compiled by `docs_samples`, not run in a window), five glossary terms, the two indexes and "I want to"; `renderer.md`'s anti-aliasing section no longer says Metal is missing. `--all -L docs` 13 of 13.
- **Full run** (after the review's fixes): `ran 14724 of 14724 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 619 s`, 14531 passed, 192 skipped, 1 failed (`X11: when the owner goes away mid-request the request still ends`, which passed 5 of 5 alone: `KNOWN-ISSUES.md`).
- **End-of-phase review**, high effort, uncapped, over `e3a6343d..c7e9461c` (Days 609-623; generated files, the asset MCP server and the editor notes left out): 9 findings.

| Finding | Outcome |
|---|---|
| A material template without motion modules was not drawn under `taa`, the default | fixed: it draws and leaves the motion target alone; regression test, seen to fail without the fix |
| C API surfaces did not tell the render scene that the render origin moved, so motion was wrong for one frame | fixed; no test |
| The multisampled tone map leaked a bind group layout every frame when its shader failed | fixed; no test (needs a failing shader creation) |
| A failed upload of an SMAA table was ignored | fixed: the pass reports itself invalid; no test (needs a failing upload) |
| Stale `KNOWN-ISSUES.md` entry about SPIR-V-only shaders | fixed |
| Stale comments: `FrameData`'s size, "SPIR-V and DXIL so far" | fixed |
| A duplicated input in `shaders/build.conf` | fixed |
| Under multisampling particles test depth at the first sample only | declined: documented, and testing per sample costs the particle shader once a sample |
| Metal does not check a misused `ResolveQueries` | left open: it needs a Mac to build; `KNOWN-ISSUES.md` |

The fixes change shared code after the Windows and macOS days: those machines have not built them.
