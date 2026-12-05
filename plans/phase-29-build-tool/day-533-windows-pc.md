# Phase 29 / Day 533 — Windows: `vsebuild` on the PC

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 532.

Build and run everything on the Windows PC with `vsebuild`; the Windows code is written and fixed there.

## Tasks

- [ ] Before switching anything: the CMake baseline numbers for `windows-msvc` (clean, no-change, one-file, foundation header; Ninja), recorded in the spec. **Moved to the phase's end (the user, 2026-12-05: the PC was on battery, so its timings would not be comparable):** measured with the `vsebuild` figures on Day 536, while CMake still builds (it is deleted on Day 537), on mains power.
- [ ] `bootstrap.ps1` from PowerShell and `bootstrap.sh` from Git Bash produce the tool; the Windows discovery (vswhere, the registry, the SDK, clang-cl) finds what the toolchain files find; `os::Process` on Windows passes its tests (quoting, pipes, job objects).
- [ ] `windows-msvc` (plain, asan) and `windows-clang-cl` (plain), unity on and off: built; `/showIncludes` dependencies (with the PC's locale); windowed programs through their source pragma (console linked, as Day 509 says); PDBs; the D3D12 backend; Vulkan when the SDK is found (`--windows-vulkan`); DbgHelp in place of libbacktrace; the shared library's import library.
- [ ] `vsebuild compare-cmake` clean for both compilers (unity off), with Windows' intended differences listed; the test lists equal to ctest's; `vsebuild test --all --flavor all` results the same as the CMake run's; the Debug CRT dialog does not appear under the runner (Day 519).
- [ ] Windows details of the inventory: the ASan runtime DLLs copied beside every asan executable before discovery runs it, `engine.manifest` embedded with `mt.exe`, the filtered Vulkan SDK headers, the Developer Command Prompt check, `clang_rt.builtins-x86_64.lib`, `/STACK` and the runtime library (inventory engine #33, #36, #48, #57, #69; tests C21).
- [ ] Day 530's discovery tests on the real machine.
- [ ] Build clean with MSVC and clang-cl; the day's `ran X of Y` lines recorded for both systems; `/code-review high` on the PC-side diff; `STATUS.md` and `KNOWN-ISSUES.md` current; commit and push.

**Done:** On the PC, both compilers build everything under `vsebuild`, the comparison is clean, and the tests give the same results as under CMake.

## Progress (2026-12-05, the PC; the day is not done)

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
- **Moved:** the CMake baseline (first task) goes to Day 536 (the user: the PC was on battery).

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
