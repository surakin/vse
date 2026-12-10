# Phase 29 / Day 533 — Windows: `vsebuild` on the PC

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 532.

Build and run everything on the Windows PC with `vsebuild`; the Windows code is written and fixed there.

## Tasks

- [x] (moved) Before switching anything: the CMake baseline numbers for `windows-msvc` (clean, no-change, one-file, foundation header; Ninja), recorded in the spec. **Moved to the phase's end (the user, 2026-12-05: the PC was on battery, so its timings would not be comparable):** measured with the `vsebuild` figures on Day 536, while CMake still builds (it is deleted on Day 539), on mains power.
- [x] `bootstrap.ps1` from PowerShell and `bootstrap.sh` from Git Bash produce the tool; the Windows discovery (vswhere, the registry, the SDK, clang-cl) finds what the toolchain files find; `os::Process` on Windows passes its tests (quoting, pipes, job objects).
- [x] `windows-msvc` (plain, asan) and `windows-clang-cl` (plain), unity on and off: built; `/showIncludes` dependencies (with the PC's locale); windowed programs through their source pragma (console linked, as Day 509 says); PDBs; the D3D12 backend; Vulkan when the SDK is found (`--windows-vulkan`); DbgHelp in place of libbacktrace; the shared library's import library.
- [x] `vsebuild compare-cmake` clean for both compilers (unity off), with Windows' intended differences listed; the test lists equal to ctest's; `vsebuild test --all --flavor all` results the same as the CMake run's; the Debug CRT dialog does not appear under the runner (Day 519).
- [x] Windows details of the inventory: the ASan runtime DLLs copied beside every asan executable before discovery runs it, `engine.manifest` embedded with `mt.exe`, the filtered Vulkan SDK headers, the Developer Command Prompt check, `clang_rt.builtins-x86_64.lib`, `/STACK` and the runtime library (inventory engine #33, #36, #48, #57, #69; tests C21).
- [x] Day 530's discovery tests on the real machine.
- [x] Build clean with MSVC and clang-cl; the day's `ran X of Y` lines recorded for both systems; `/code-review high` on the PC-side diff; `STATUS.md` and `KNOWN-ISSUES.md` current; commit and push.

**Done:** On the PC, both compilers build everything under `vsebuild`, the comparison is clean, and the tests give the same results as under CMake.

## Results (2026-12-05 and 2026-12-06, the PC)

- **Bootstrap:** `bootstrap.ps1` builds `build\bootstrap\vsebuild.exe` after one MSVC warning fix (C4456, shadowed `why` in
  `exec/executor.cpp`); `bootstrap.sh` refuses on Windows and names `bootstrap.ps1`. `vsebuild configure windows-msvc` finds the
  same MSVC (Build Tools 14.51), SDK (10.0.26100.0) and Vulkan SDK as the CMake toolchain files.
- **Planning on Windows** (code written on Linux, first run here): a build-file section of other platforms is dropped before its
  sources are read (a `*_linux_test.cpp` the Windows scan never lists); tests of a flavor the platform never builds (tsan on
  Windows) are not registered; the module map's Wayland and X11 libraries are not given to `platform` off Linux.
- **Windows system libraries** in the modules' build files, as CMake's targets link them (`os`, `io`, `settings`, `debug`,
  `platform`, `net`, `audio`, `rhi/dx12`); the tree's copy of the Vulkan headers is a header-only probe `os` names (CMake's
  `foundation_base` exports it).
- **Build files:** Breakpad's `_UNICODE UNICODE`, sentry's Windows screenshot source and no `_WIN32_WINNT` (as CMake), `/utf-8`
  for both; the scene hosts take the Win32 window; the Linux-only hosts and tests (`host_surface`, the tutorial, the C API bench)
  and `tests/docgen` (not built on Windows by CMake) are limited to their platforms; `tests/windows/build.conf` makes CMake's
  six programs and three Catch2 executables there; `tests/debug` takes `tests/windows/support`; `tests/rhi` keeps its DX12
  tests on Windows (new keys `linux_exclude`, `windows_exclude`, `macos_exclude`).
- **Engine:** `engine/platform/windows/win32_window.cpp` qualifies `os::detail::NextResizeSerial` (a unity batch also holds
  `win32::detail`; CLAUDE.md's unity rule, step 2).
- **CMake:** the Windows branch of the root `CMakeLists.txt` never wrote `build_paths.h` (the CMake build stopped at the first
  target that reads it): it calls `engine_generate_build_paths()` as the other branches do.
- **The MSVC compile rule follows CMake's:** no `/TC` for C, `/EHsc` and the production options for C++ only, the toolchain's
  system directories before the build type's flags, `/std:c++20` before the runtime flag, `/FS` after it, the sanitizer before
  a test's `/EHsc`; a target's own `/O1`/`/O2`/`/Ox` drops `/Od /Ob0` (LuaJIT).
- **`compare-cmake` on Windows:** cl's `-X` is its `/X`, a repeated `/Zi`, `/FS` or `/external:W0` counts once, a joined
  `/external:I<dir>` is an include directory, a program is named without `.exe`, a library named without a directory is a system
  library, `/pdb:` and `/implib:` are outputs. The intended differences are split: `cmake_differences.txt` (every platform),
  `cmake_differences_posix.txt` (Linux and macOS; the 54 lines that were stale on Windows), `cmake_differences_windows.txt` (new);
  the command reads the platform's file after the shared one.
- **`compare-cmake` is clean for both compilers (unity off; the CMake trees `build/cmake-msvc-nounity` and
  `build/cmake-clang-cl-nounity`, built with `ninja -d keeprsp` so the response files stay):** MSVC (plain and asan) `2712
  compiles and 213 links compared; 13604 listed differences, 0 not listed, 0 stale entries`; clang-cl (plain) `1587 compiles and
  148 links compared; 12361 listed differences, 0 not listed, 0 stale entries`. Fixed on the way: the script demo's tests are
  Linux only (`tests/script_demo/build.conf`, as CMake: the user's decision of 2026-11-19), the TSan canary and the TSan option
  files are not built on Windows, `surface_wayland_test.cpp` is Linux only, the debug plugin's `-fvisibility=default` and
  Catch2's `-ffile-prefix-map` are Linux and macOS options (clang-cl refuses them), and sentry and Breakpad give clang-cl `/utf-8`
  as well. The comparison reads clang-cl's options in either spelling and leaves out its dependency-file options and `--`; the
  Windows differences are split by compiler (`cmake_differences_windows_msvc.txt`, `..._clang_cl.txt`), and a line may name the
  flavor its difference comes from (`only-vsebuild[asan]|...`): it is not judged stale in a tree that compiles nothing in that
  flavor (the clang-cl tree is plain only). The intended differences (the CMake-only ones listed in KNOWN-ISSUES.md: the
  portable 128-bit tests under clang-cl, `windows_header_check`) are in those files with a reason each.
- **Built under `vsebuild`, every flavor, no failure:** `windows-msvc` unity on (plain and asan; after `gdi32` for sentry's
  Windows screenshot and `dbghelp` for `crash_extract`, `tools/crash_extract/build.conf`) and unity off (3085 commands, 404 s);
  `windows-clang-cl` unity on and off (plain).
- **`vsebuild_tests` on Windows (ctest, the MSVC CMake tree):** `100% tests passed out of 194` (plain and asan). Two tests had
  POSIX assumptions and now hold on Windows too: `a node's post commands run after it` fails a post command with the fake
  compiler's `--fail` instead of `/bin/sh` (the signal case stays POSIX's), and `Dependency check: an include through a missing
  directory` expects Windows to resolve `ghost/../mid/b.h`, as its compiler does. New tests: the MSVC rule for C files and a
  target's own optimization, the Windows and clang-cl spellings of the comparison, the `[flavor]` qualifier, and the scan
  fixture `tests/plat` (a section of another platform, a tsan test, a platform `exclude`).
- **`vsebuild_tests` after the last changes:** `100% tests passed out of 195` (plain and asan; the new case is the executor's copy node).
- **The tests (the last lines of each run):**
  - MSVC, both flavors, `vsebuild test --all --flavor all --no-display --label-exclude soak --name-exclude "Resets in a loop on a real device" --timeout 60`: `ran 8671 of 8848 tests (phases: all; flavors: all; display: excluded; crash tests: included; soak: included) in 591 s` (the left-out 177: the window tests, which inject input, the soak forms and the real-device reset loop). The failures were cap timeouts of slow asan tests under 16 parallel runs, GPU contention (`InjectDeviceLoss on DX12`, `engine_c_acceptance_scene`: `DXGI_ERROR_DEVICE_REMOVED` while other tests used the GPU), `Throughput scales with participant count` (known), `renderer_demo_screenshot_dx12` (a regex of the new section, fixed), `engine_shared_option` (below) and `engine_c_runtime` (below). Run alone, one at a time, with a 300 s cap, the 32 tests that failed passed (`ran 32 of 8850 ... in 2466 s`) except `engine_shared_option`, fixed afterwards and passing.
  - CMake's side, `ctest -j16 --timeout 60 -LE "display|soak" -E "Resets in a loop on a real device|^test_phase_script_"` over `build/cmake-msvc-nounity`: `99% tests passed, 22 tests failed out of 8705` in 596 s: the same cap timeouts (asan), `engine_shared_option` (SEGFAULT: the same defect), four tests that failed under load only (`DX12 refuses SPIR-V ...`, `DX12 refuses a uniform range ...`, `Windows: install, uninstall, install and a refused second install ...`, `A second coroutine waiting in the same direction on a socket is refused`); those four, `InjectDeviceLoss`, `engine_c_acceptance_scene`, `engine_c_runtime` and `Throughput` pass alone under ctest. The two systems give the same results apart from what contention decides.
  - clang-cl (plain), `vsebuild test --all --flavor all --no-display ...`: `ran 4626 of 4730 tests ... in 199 s`; the six that failed (`Throughput`, three cap timeouts, `Vulkan devices are destroyed and recreated with nothing left over`, `engine_shared_option` from the old checker) pass alone. Its test list equals ctest's apart from the 28 `[portable]` 128-bit tests (CMake builds them under clang-cl; vsebuild on Linux and macOS only) and the known groups.
- **A real defect found by the first Windows run of a gate:** `engine_library_check --mode option` collected line views from a temporary `Text` that was gone at the end of the statement (twice, and a third in the same file): Linux's allocator left the bytes, MSVC's debug heap did not, so the check failed (`vsebuild`) or crashed (CMake's build of the same program). The text is now held in a local. The test `engine_shared_option` failed here before the fix.
- **The Debug CRT dialog:** none appeared in any run (the crash tests included).
- **Windows details of the inventory, on this machine:** the ASan runtime DLLs are copied beside every asan program by a build step of the executor (`vsebuild:copy`, once per directory; CMake's `engine_asan_runtime`); `engine.manifest` is embedded with `mt.exe` (the test `windows_manifest` reports the UTF-8 code page and per-monitor-v2 DPI); the Vulkan SDK headers are copied into the tree and reach the compiles (a header-only probe `os` names); the Developer Command Prompt check refuses a prompt that names another MSVC (exit 2, nothing written) and only warns when an override chose the toolset; `/STACK` (the debug tests) and clang-cl's compiler-rt builtins work (the tests pass); the toolchain discovery agrees with CMake's (the compile commands of both name the same compiler and the same system include directories). The shared library: `vsebuild configure --shared` builds `include/engine/engine.dll` with its import library `engine.lib` (16 s), and the DLL exports exactly `engine_get_api`, as `abi/engine.exports` lists. Not done on Windows: the shared library's own tests (they are CMake's only for now: the Day 525 entry) and `abi_check` against the DLL.
- **`engine_c_runtime` stalls under load** (open, `KNOWN-ISSUES.md`): alone 3 to 4 s; under 16 parallel tests it timed out at 60 s, took 44.6 s, and its asan form was still running at 100 s, in `destroy` (a debugger attached with `lldb` shows the scheduler's I/O thread inside the loader's thread exit, `LdrShutdownThread` → `RtlFreeActivationContextStack`, waiting). The Windows hosted runner's hang of CI run 8 is probably this. The program now prints its steps with times, ends itself after 120 s and joins its watchdog.
- **New `vsebuild test` options:** `-R`/`--name` and `--name-exclude` (ctest's `-R` and `-E`), `--timeout` (a cap on every test's time), and `windows_items`/`linux_items`/`macos_items` in a `[test]` section.
- **Moved:** the CMake baseline (first task) goes to Day 536 (the user: the PC was on battery).

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff (`ab2a9068` to the working tree): 5 findings (1 important, 4 nits).

- **Fixed:** the watchdog thread added to `host_runtime` was never joined (and slept 120 s): under ThreadSanitizer on Linux a thread left at exit is a thread leak and would have failed `engine_c_runtime_tsan`. It polls a flag now and `main` joins it before every exit; `engine_c_runtime` and its asan form pass on Windows. `vsebuild test --timeout N` wrapped above 4294967295 (a 32-bit field): now refused with the range. No regression test for the first (the Linux tsan run is the check, filed below) or the second (an option of `main.cpp`, which has no unit tests).
- **Declined, with reasons:** a bare `x.lib` link argument is treated as a system library, so a library in the build tree's root named without a directory would be taken for one (no target builds one there; a nit). Two comment blocks in `main.cpp` overlap (cosmetic). The platform changes of the scan (a section of another platform dropped first, `linux_exclude`, `linux_items`, the tsan tests left out on Windows) ran on Windows only: the scan fixture test runs the Linux and macOS scans from fixtures and passes, and the Linux and macOS runs are filed in `KNOWN-ISSUES.md`.
