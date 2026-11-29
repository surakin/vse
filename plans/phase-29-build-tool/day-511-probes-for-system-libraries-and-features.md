# Phase 29 / Day 511 — Probes: System Libraries, SDKs and Feature Defines

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 510.

What `find_package` and `pkg_check_modules` find today, found by the tool itself.

## Tasks

- [ ] `tools/vsebuild/probe/pc_file.*`: a reader for `.pc` files (variables, `${var}` expansion, `Cflags`, `Libs`, `Libs.private`, `Requires`, version comparisons), searching `PKG_CONFIG_PATH`, `PKG_CONFIG_LIBDIR` and the system's default directories (the list per distribution family written in the guide); no `pkg-config` program is run.
- [ ] Probes for every system library of the inventory (Linux: `wayland-client`, `wayland-cursor`, `xkbcommon` if used, `x11`, `xcb`, `xcursor`, `xi`, `xfixes`, `libpipewire-0.3`, `alsa`, `vulkan`, `dl`, `pthread`; Windows: the Vulkan SDK from `VULKAN_SDK` (`--windows-vulkan=auto` drops Vulkan with a message when absent, as CMake does today), the D3D12/DXGI system libraries; macOS: the frameworks), each falling back to a plain library search when no `.pc` exists, and each reported by `vsebuild configure`.
- [ ] `slangc` (optional, with the pinned version of `BUILD.md`): found or reported absent; the shader re-mint step is offered only when found.
- [ ] Feature defines from the probes: `ENGINE_RHI_HAVE_VULKAN`, `ENGINE_RHI_VULKAN_IN_BUILD`, `ENGINE_RHI_HAVE_DX12`, `ENGINE_RHI_HAVE_METAL`, `ENGINE_AUDIO_HAVE_PIPEWIRE`, `ASSET_MINT_HAVE_LUAJIT`, with the targets each applies to (as the inventory lists them).
- [ ] The probe cache in the build tree (inputs: the configuration, the environment variables read, the `.pc` files' sizes and times); `vsebuild configure --fresh` drops it.
- [ ] The map's `syslib` lines are read as probe names during coexistence (the CMake imported target names stay until Day 536, mapped by a table in the tool).
- [ ] Comparison with CMake: on this machine, every library and define CMake found (`CMakeCache.txt` of the `linux` tree) is found the same; differences recorded.
- [ ] Tests: `.pc` fixtures (nested `Requires`, variables, a missing dependency, a version too old), the cache's invalidation.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 537.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild configure linux` reports the same system libraries, SDKs and feature defines as the CMake configure on this machine, from its own `.pc` reader.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
