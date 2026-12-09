# Phase 29 / Day 511 — Configurations and Compiler Discovery

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 510 (`os::Process`, to run the compilers).

The six presets as named configurations, and the compilers found without CMake.

## Tasks

- [x] `tools/vsebuild/toolchain/`: `Toolchain` (family clang/gcc/apple-clang/msvc/clang-cl, version, compiler, C compiler, archiver, linker, resource compiler, target platform and architecture, system root, the host toolchain for host steps), `DiscoverToolchain(configuration) -> Result<Toolchain>`.
- [x] Linux: `clang++` if installed, else `g++` (the CMake rule); versions read from `--version`; the minimum versions of `BUILD.md` enforced with a message naming the found and the needed version; `llvm-ar`/`ar`; `lld` only if CMake uses it today (the inventory says).
- [x] Windows (written and tested from recorded vswhere, registry and directory fixtures on Linux; proven on Day 533): vswhere `-latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`, the MSVC version directory, the Windows SDK from the registry, LLVM's `clang-cl` for `windows-clang-cl`, the MSVC and SDK include and library directories passed as flags (`/external:I` with `/external:W0` for cl, `/imsvc` for clang-cl, `/LIBPATH:`), never read from the environment, without a developer prompt; a Developer Command Prompt whose `VCToolsInstallDir` or `WindowsSdkDir` names a different MSVC or SDK than the one found stops configuring with the message `windows-common.cmake` gives (inventory engine #33, #34).
- [x] macOS (fixtures on Linux; proven on Day 534): the Command Line Tools' clang, the SDK path (`xcrun --show-sdk-path` or the CLT directory), `-arch arm64`/`x86_64` and the deployment target 13.3 of the presets; `ENGINE_COMPILE_ONLY` when the target architecture cannot run on the host.
- [x] The configurations as data in `tools/vsebuild/configurations.cpp`: `linux`, `linux-nojit`, `windows-msvc`, `windows-clang-cl`, `macos-clang-x86_64`, `macos-clang-arm64`, each with its toolchain request, flavors and defaults (debug, unity on); options `--shared`, `--unity=on|off`, `--compile-only`, `--split-debug-info`, `--dsym`, `--force-debug-checks`, `--force-slow-checks`, `--windows-vulkan=auto|on|off`, `--jit=on|off`, `--compiler=clang|gcc` (Linux).
- [x] `vsebuild configure <configuration> [options]` writes `build/vse-<configuration>/vsebuild.conf` (the person's choices, in the config-text format, kept across runs) and prints the result; a later `vsebuild build` in that directory reads it; a changed choice reconfigures.
- [x] Sanitizer probes: compile and link a one-line program per flavor (asan, tsan) and drop the flavor with a printed reason when it fails (the CMake `ENGINE_HAVE_ASAN/TSAN` logic).
- [x] Tests: discovery from fixtures for every family (found, missing, too old, several versions installed: the newest wins), the configuration table, the choices file round trip.
- [x] Build types: `--build-type debug|release|relwithdebinfo|minsizerel` (default debug, as the presets); the global defines `ENGINE_BUILD_CONFIG` and `ENGINE_CRASH_HANDLER_DEFAULT` (0 in `release` and `minsizerel`) as the root `CMakeLists.txt` sets them (inventory engine #5, #9, #10).
- [x] AddressSanitizer is never enabled for clang-cl, whatever the probe says (CMake disables it by rule; inventory engine #55); `ENGINE_VULKAN_SDK` and the other overrides of the root `CMakeLists.txt` keep their meaning as options or environment variables (inventory engine #25, #26).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild configure linux` (and `--compiler=gcc`) finds the compilers and sanitizers CMake finds on this machine; the Windows and macOS discovery passes its fixture tests.

## Notes

- **What was built (2026-11-30, Linux).** `tools/vsebuild/toolchain/` (`host.h`: the `DiscoveryHost` interface and `SystemHost`;
  `toolchain.h`: `Toolchain`, `ToolchainRequest`, `DiscoverToolchain`, versions and the minimums), `tools/vsebuild/configurations.h`
  (the six configurations, `Choices`, the options, `vsebuild.conf`, the sanitizer options, `ResolveTree`, `DescribeTree`),
  `tools/vsebuild/windows/registry_windows.cpp` (the registry reads, Windows only), the `configure` command in `main.cpp`, and
  `tests/vsebuild/toolchain_test.cpp` with `fake_host.h` and three recorded machines (`fixtures/toolchain/linux.txt`, `windows.txt`,
  `macos.txt`). The signature is `DiscoverToolchain(ToolchainRequest, DiscoveryHost*, Toolchain*, Text* error) -> bool`, not
  `(configuration) -> Result<Toolchain>`: the host is the seam the fixture tests need, and the tool reports errors as texts.
- **Done condition, measured on this machine:** `vsebuild configure linux` finds `/usr/bin/clang++` 23.1.5 with `/usr/bin/llvm-ar`, and
  `--compiler=gcc` finds `/usr/bin/g++` 16.2.1 with `/usr/bin/ar`; both keep plain, asan and tsan. These are the compilers and archivers of
  `build/linux` and `build/check-gcc` (`CMAKE_AR`), and CMake builds both sanitizer flavors with both. CMake links through the compiler
  driver without `-fuse-ld` (no `lld`), and so does the tool. The Windows and macOS discovery pass their fixture tests.
- **Minimum versions (new in `BUILD.md`):** BUILD.md named no minimum before ("C++20"). The ones enforced are Clang and clang-cl 18 (the CI
  image's Clang, Ubuntu 24.04), GCC 13 (Ubuntu 24.04's, not tried), Apple clang 17 (the Command Line Tools in use) and `cl` 19.40 (not
  tried); `KNOWN-ISSUES.md` says which were never built with.
- **The choices file:** `vsebuild.conf` holds only the choices; a later command re-runs the discovery from them (a few `--version` runs).
  Caching the discovery and the probes in the tree comes with the probes (Day 512), which the design's "results are cached" names.
- **Options as flags:** the boolean CMake options are `--name` and `--no-name` (so a kept choice can be turned off), `--unity` and `--jit`
  take `on|off` as the plan wrote them. The Windows overrides are options (`--vs-install-dir`, ...) and, as in the toolchain files, the
  environment variables of their CMake names.
- **Scoped runs (after the review's fixes):** plain `ran 275 of 12685 tests (phases: 3 12 29; flavors: plain; display: excluded; crash tests:
  excluded; soak: excluded) in 26 s`, asan `ran 243 of 12687 tests (phases: 3 12 29; flavors: asan; display: excluded; crash tests: excluded;
  soak: excluded) in 17 s`, tsan `ran 66 of 12689 tests (phases: 3 12 29; flavors: tsan; display: excluded; crash tests: excluded; soak:
  excluded) in 5 s`, all passed; `vsebuild_tests` (66 cases) passed in the Clang unity, GCC and unity-off trees. `vsebuild_tests` `[toolchain],[configure]` (21 cases) passed in the Clang unity, GCC and unity-off trees and
  in the asan and tsan flavors. `ctest -L docs` 13 of 13. `bootstrap_sources_check` now skips other platforms' tool sources and reads the
  platform file's own tool includes (`windows/registry_windows.cpp`); the bootstrap needs 22 engine sources (with `os/process.cpp` and
  `os/posix/process.cpp`).

- **Was Day 510 until 2026-11-30**, when `os::Process` moved before it.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 8 findings (2 important, 6 nits), all fixed. The four with behavior have regression tests,
each shown to fail with its fix reverted.

1. **Important: `macos-clang-arm64` turned LuaJIT's JIT on**, where the preset leaves it off (`third_party/luajit/CMakeLists.txt`, the
   arm64 segfault in `KNOWN-ISSUES.md`). The configuration's default is now off; the presets test checks both macOS configurations.
2. **Important: cl's version was read after the English word `Version`**, and the banner is translated with a language pack (French
   `version ... pour x64`, Chinese `... 19.51.36231 版`). It is now the first `N.N.N` of the banner; a test reads both translations.
3. A key left out of a hand-edited `vsebuild.conf` fell back to the generic default instead of the configuration's (`jit` on in a
   `linux-nojit` tree). `ReadChoices` now starts from the named configuration's defaults; tested.
4. A relative `CXX`/`CC` with a directory part was kept relative, so the tree depended on where `configure` ran. Refused now, with the
   message to give an absolute path or a name on `PATH`; tested.
5. A failed write of `.vsebuild/configured.txt` was reported as `vsebuild.conf`: each file is written and named on its own.
6. The message for a configuration of another system named the target twice; it now says `cannot configure a windows configuration
   on this linux machine` (test updated).
7. `FindInPath`'s comment said only Windows skips relative `PATH` entries; every platform does, and the comment says so.
8. `SystemHost::Run` ignored a failed `CollectOutput`; such a run now reports exit code -1 instead of a clean exit with partial output.
