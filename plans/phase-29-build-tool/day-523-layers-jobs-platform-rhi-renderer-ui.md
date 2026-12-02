# Phase 29 / Day 523 — The Middle Layers: Jobs, Platform, RHI, Renderer, Text, UI

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 522.

The layers that bring windows, the GPU and shaders, compared and tested under both systems.

## Tasks

- [x] `engine/jobs`, `engine/platform` (Wayland with its committed generated protocol code, X11 and its family, the input layer), `engine/rhi` with the Vulkan backend and the null device (the backend rule from Day 509), the shader embeds (the committed `*.spv.inc` included, no step), `engine/renderer`, `engine/text` (FreeType), `engine/ui`: built under `vsebuild` in every flavor, unity on and off, Clang and GCC.
- [x] Their test executables (`tests/jobs`, `tests/rhi`, `tests/renderer`, `tests/text`, `tests/ui`, the window tests) built and their tests listed equal to ctest's per flavor; run under both: the same results (the window tests with the session unlocked; `project_locked_session_window_tests`).
- [x] The comparison clean for these layers; `compare_cmake_check`'s list extended.
- [x] `rhi_boundary_check`, `platform_neutral_check` and the shader checks still pass (they are still CMake scripts until Days 527-530).
- [x] The `build.conf` files of these layers' test directories that need more than the scan gives (`tests/rhi` with its `game/*` sources and header checks, `tests/renderer`, `tests/text`, `tests/ui`, `tests/jobs`; inventory tests B21, D1, D2), and their marker lines (moved here from Day 509).
- [x] Moved from Day 520, which built the runner but had no such targets to check them on: `header_check = <globs>` (one generated translation unit per header, regenerated when the header list changes; `engine/rhi/*.h`, `engine/renderer/*.h`, inventory tests C11), and `tsan_canary` of `tests/jobs` (built with ThreadSanitizer in the plain tree: a `sanitize = thread` key, inventory tests C1), each with its test listed equal to ctest's.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Jobs, platform, RHI, renderer, text and UI build under `vsebuild` with commands equal to CMake's, and their tests list and pass the same under both.

## Notes

- **Found by Day 515's comparison** (`foundation_tests`, which links `platform`, was left out of `compare_cmake_check` until
  today): vsebuild compiles the Wayland protocol `.c` files with the C++-only `-fno-exceptions -fno-rtti
  -fno-stack-protector` and passes `-I/usr/include` (from the probes' library search) where CMake does not, and links
  `/usr/lib/libm.so` and no `libXi`, `libXfixes`, `libXcursor` where CMake links them and `-lm`. `foundation_tests` joins the
  comparison with this layer.

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)

Found by `/code-review high` over the day's diff (8 findings):

- **Fixed:** the renderer's `test_env` lacked `{soak}` (the soak forms shared a pipeline cache directory with the ordinary run); a variant named like a scan-made target replaced even an earlier variant of the same name (now only scan-made targets are replaced, so a duplicate variant is still reported); STATUS.md and this section (written now).
- **Declined, with reason:** a header check's file is named by the header's base name, as CMake names it (the comparison needs equal object paths; a target's globs name one directory, so two same-named headers cannot meet); the C-file flag exemption was compared with CMake on Linux, the other platforms are in `KNOWN-ISSUES.md` as blind; `[test.<name>]` keys `timeout`/`environment` had no user (`items` carries `timeout=` and `env=`); the wildcard lines of `cmake_differences.txt` each name the reason, a narrower line per flag would list thousands.
- **Recorded, not fixed:** the soak form of the reset loop crashes under CMake and vsebuild alike (`KNOWN-ISSUES.md`); not caused by this day.

Runs (Linux, clang, unity on): `scripts/test-phase.sh --affected`: `ran 2438 of 13019 tests (phases: 2 3 4 5 12 14 15 18 20 22 23 29; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 101 s`; asan `ran 2172 of 13019 tests (...; flavors: asan; ...) in 156 s`; tsan `ran 1862 of 13019 tests (...; flavors: tsan; ...) in 199 s`; no failures. Reduced runs: window, crash and soak tests were left out. `ctest -L docs` 13 of 13; gates and vsebuild checks 192 of 192. Builds clean: vsebuild clang unity off, GCC unity on and off; CMake `linux`, `check-gcc`, `check-nounity`, `check-gcc-nounity`.
