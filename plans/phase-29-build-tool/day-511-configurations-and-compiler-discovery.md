# Phase 29 / Day 511 — Configurations and Compiler Discovery

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 510 (`os::Process`, to run the compilers).

The six presets as named configurations, and the compilers found without CMake.

## Tasks

- [ ] `tools/vsebuild/toolchain/`: `Toolchain` (family clang/gcc/apple-clang/msvc/clang-cl, version, compiler, C compiler, archiver, linker, resource compiler, target platform and architecture, system root, the host toolchain for host steps), `DiscoverToolchain(configuration) -> Result<Toolchain>`.
- [ ] Linux: `clang++` if installed, else `g++` (the CMake rule); versions read from `--version`; the minimum versions of `BUILD.md` enforced with a message naming the found and the needed version; `llvm-ar`/`ar`; `lld` only if CMake uses it today (the inventory says).
- [ ] Windows (written and tested from recorded vswhere, registry and directory fixtures on Linux; proven on Day 533): vswhere `-latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`, the MSVC version directory, the Windows SDK from the registry, LLVM's `clang-cl` for `windows-clang-cl`, the MSVC and SDK include and library directories passed as flags (`/external:I` with `/external:W0` for cl, `/imsvc` for clang-cl, `/LIBPATH:`), never read from the environment, without a developer prompt; a Developer Command Prompt whose `VCToolsInstallDir` or `WindowsSdkDir` names a different MSVC or SDK than the one found stops configuring with the message `windows-common.cmake` gives (inventory engine #33, #34).
- [ ] macOS (fixtures on Linux; proven on Day 534): the Command Line Tools' clang, the SDK path (`xcrun --show-sdk-path` or the CLT directory), `-arch arm64`/`x86_64` and the deployment target 13.3 of the presets; `ENGINE_COMPILE_ONLY` when the target architecture cannot run on the host.
- [ ] The configurations as data in `tools/vsebuild/configurations.cpp`: `linux`, `linux-nojit`, `windows-msvc`, `windows-clang-cl`, `macos-clang-x86_64`, `macos-clang-arm64`, each with its toolchain request, flavors and defaults (debug, unity on); options `--shared`, `--unity=on|off`, `--compile-only`, `--split-debug-info`, `--dsym`, `--force-debug-checks`, `--force-slow-checks`, `--windows-vulkan=auto|on|off`, `--jit=on|off`, `--compiler=clang|gcc` (Linux).
- [ ] `vsebuild configure <configuration> [options]` writes `build/vse-<configuration>/vsebuild.conf` (the person's choices, in the config-text format, kept across runs) and prints the result; a later `vsebuild build` in that directory reads it; a changed choice reconfigures.
- [ ] Sanitizer probes: compile and link a one-line program per flavor (asan, tsan) and drop the flavor with a printed reason when it fails (the CMake `ENGINE_HAVE_ASAN/TSAN` logic).
- [ ] Tests: discovery from fixtures for every family (found, missing, too old, several versions installed: the newest wins), the configuration table, the choices file round trip.
- [ ] Build types: `--build-type debug|release|relwithdebinfo|minsizerel` (default debug, as the presets); the global defines `ENGINE_BUILD_CONFIG` and `ENGINE_CRASH_HANDLER_DEFAULT` (0 in `release` and `minsizerel`) as the root `CMakeLists.txt` sets them (inventory engine #5, #9, #10).
- [ ] AddressSanitizer is never enabled for clang-cl, whatever the probe says (CMake disables it by rule; inventory engine #55); `ENGINE_VULKAN_SDK` and the other overrides of the root `CMakeLists.txt` keep their meaning as options or environment variables (inventory engine #25, #26).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild configure linux` (and `--compiler=gcc`) finds the compilers and sanitizers CMake finds on this machine; the Windows and macOS discovery passes its fixture tests.

## Notes

- **Was Day 510 until 2026-11-30**, when `os::Process` moved before it.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
