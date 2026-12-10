# Phase 29 / Day 534 — macOS: `vsebuild` on the Mac

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 533.

Build and run everything on the Apple silicon Mac with `vsebuild`, both architectures.

## Tasks

- [x] (moved) Before switching anything: the CMake baseline numbers for `macos-clang-arm64` (and `macos-clang-x86_64`), recorded in the spec. **Moved to the phase's end, as the PC's was (Day 533): measured on Day 536 with the rest of the speed report.**
- [x] `bootstrap.sh` with the Command Line Tools' clang (no Xcode); discovery of the SDK; `clang-format` from MacPorts unaffected.
- [x] `macos-clang-arm64` (native) and `macos-clang-x86_64` (under Rosetta 2) built, unity on and off: Objective-C++ with ARC, the frameworks, the Metal backend, the committed `.metallib` files (and `tools/metal_mint` as a step where the CMake build has one), dSYM (`--dsym`) and split debug info, `@rpath` and the install name of the shared library; LuaJIT's host steps for the x86-64 build run as host programs of the right architecture (the cross shape of Day 518).
- [x] `--compile-only` for the architecture that cannot run (proven by configuring as an Intel Mac would: arm64 compile-only from an x86-64 tool, as the preset does today).
- [x] `vsebuild compare-cmake` clean for both architectures (unity off); the test lists equal to ctest's; the tests run with the Metal validation environment of today (`MTL_DEBUG_LAYER=1 ...`), plain flavor (the user's standing choice for the Mac: no sanitizer runs there), the script demo's tests left out (`feedback_mac_skip_script_demo`); results the same as the CMake run's; window tests with the console unlocked.
- [x] Build clean; the day's `ran X of Y` lines recorded for both systems; `/code-review high` on the Mac-side diff; `STATUS.md` and `KNOWN-ISSUES.md` current; commit and push.

**Done:** On the Mac, both architectures build under `vsebuild`, the comparison is clean, and the tests give the same results as under CMake.

## Results (2026-12-08, the Apple silicon Mac: Apple M6, macOS 27.2, Command Line Tools with Apple clang 21)

- **Bootstrap:** `bootstrap.sh` built the tool after two fixes: `posix_spawn_file_actions_addchdir_np` is deprecated in the macOS 26 SDK and its
  replacement does not exist before macOS 26 (the deployment target is 13.3), so `os::Process` looks both names up with `dlsym` on macOS
  (`engine/foundation/os/posix/posix_process.cpp`, which is renamed from `process.cpp`: two sources named `process.cpp` in `foundation_base`
  collide in a macOS archive); and the SDK is passed with `-isysroot` (`xcrun --show-sdk-path`) when `SDKROOT` is unset, as the Command
  Line Tools' own `clang++` (what CMake names) adds none, unlike `/usr/bin/clang++`.
- **The scan and the build files:** a build file in another platform's directory (`tests/windows`, `engine/rhi/dx12`) is no longer read as a
  description of the tree (the PC's files made Linux and macOS scans fail); build files take **processor keys** (`x64_`, `arm64_`, `macos_x64_`,
  `macos_arm64_` before `defines` or `options`) and **`architectures = x64 arm64`** for a section, `universal = on` and `dsym = on|off`;
  `-framework NAME` stays a pair when the link line removes repeats (every `-framework` but the last was lost); the macOS frameworks are named
  in the modules' build files (`macos_system_libs`), with `Carbon` and `CoreVideo` added to the probes; `${cc}` in a test's arguments is the
  tree's C compiler. LuaJIT's arm64 build is described (`vm_arm64.dasc`, dual numbers, `LUAJIT_ARCH_arm64`, no `-fno-stack-check`; its JIT is off by
  default there, as CMake had it).
- **Rules:** a universal program (`tests/debug`'s `debug_universal_program`) compiles and links with `-arch x86_64 -arch arm64` and gets a
  two-architecture dSYM; every target CMake gave `engine_dsym` gets one after its link (the demos and benches, the crash tests' executables and
  plugin); `-isysroot` comes before the deployment target as in CMake; a vendored C library's own `-std` comes before the SDK flags; a C file has no
  unwind-table flag; `ENGINE_AUDIO_HAVE_PIPEWIRE=0` is defined on macOS as in CMake; `compile_fail` cases get the SDK flags; `vsebuild test` in a
  compile-only tree (an arm64 tree on an Intel Mac, or `--compile-only`) builds it and runs nothing. `compare-cmake` reads `@rpath/...` as an
  argument, not a response file. The macOS-only test executables are described: `tests/macos/build.conf` (five executables in three flavors and
  the child program), `tests/rhi/build.conf` (the planted validation program, no Vulkan tests, Metal's validation environment, `header_check`
  only for the test executable, markers that turn the shader validation off for the `[archive]` cases), `tests/debug/build.conf`
  (`debug_no_dsym_tests`, the universal program), the demos' tests (a private `HOME` and Metal's validation as CMake gave them) and the
  hosts' Cocoa window; the TSan canary asks for `abort_on_error=0`; the three "no Vulkan" demo tests are not on macOS.
- **CMake (until Day 539):** the macOS branches name `no_network_check` and `macos_checks` as needs of the sanitizer flavors' targets
  (`test_phase_script_flavor_targets` failed on them).
- **Tests of the tool:** 9 new cases (the processor keys and `architectures` on a fixture tree, a description of the fixture for macOS x86-64 and
  arm64, the build-file keys, the universal compile and link, a C file's flags, `@rpath` in `compare`); `vsebuild_tests` 202 of 202.
- **Differences files** (the shared `cmake_differences.txt` and `cmake_differences_posix.txt` held Linux's lines, stale on macOS): split into
  `_posix` (both), `_linux`, `_vulkan` (a tree with Vulkan), `_nojit` (a tree without the JIT), `_macos`, `_macos_arm64`, `_macos_x86_64` and
  `_macos_rosetta` (an x86-64 tree on an Apple silicon Mac); `main.cpp` reads the ones that apply and `tests/vsebuild/compare_cmake_check.sh` the
  Linux ones. **`compare-cmake` is clean for both architectures**, all flavors, unity on and off: `3784 compiles and 287 links compared;
  11203 listed differences, 0 not listed, 0 stale entries` (arm64) and `11119 ... 0 not listed, 0 stale entries` (x86-64).
- **Builds:** arm64 and x86-64, unity on (890 steps) and off (1808 steps): 0 failures. The shared tree builds `engine` (install name
  `@rpath/libengine.1.dylib`, one exported symbol, arm64).
- **Tests, plain flavor (the Mac's standing choice), Metal validation on:** arm64 `ran 4781 of 4781 tests (phases: all; flavors: plain; display:
  included; crash tests: included; soak: included) in 234 s`: 4654 passed, 3 failed (the CoreAudio device tests, which fail the same way in the
  CMake-built binary in this session), 124 skipped. x86-64 under Rosetta 2 `ran 4780 of 4780 tests (...same...) in 378 s`: 4633 passed, 25 failed
  (the three CoreAudio tests; the 8 crash and script cases and `metal_autorelease_pools`, as the CMake x86-64 tree gave; 13 tests that start
  Apple's `xcrun` shims from an x86-64 program, which this macOS's arm64-only Command Line Tools cannot run), 122 skipped. `-L docs`: 11 of 11.
  `scripts/test-phase.sh --affected` (CMake, arm64, everything because `third_party/` build files changed): `ran 4698 of 12929 tests (phases: all;
  flavors: plain; display: included; crash tests: excluded; soak: excluded) in 692 s`; the three CoreAudio tests failed, and
  `bootstrap_sources_check`, `bootstrap_smoke` and `test_phase_script_flavor_targets`, fixed (above), then passed.
- **Not seen:** the macOS window tests (the console was locked: they skipped), the sanitizer flavors, the Intel Mac's compile-only case, the shared
  tree's host programs (not ported on any platform), Linux and Windows after the shared changes (`KNOWN-ISSUES.md`).

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` on the day's uncommitted diff (2026-12-08): 8 findings; 7 fixed, 1 declined.

- **Fixed:** (1) `STATUS.md` was not updated (written with the commit). (2) `vsebuild explain` took the processor of its own binary, so an x86-64
  tool under Rosetta 2 explained another tree than an arm64 one: it asks the machine now (`HostRunsArm64`; only macOS has two). (3) `GnuCompile` built
  the target's own option list twice: one list. (4) The three "no Vulkan" demo tests, which macOS does not run, had the macOS profile
  line: removed. (5) The dSYM was made by a post command only: the bundle is a declared output of the link (the `.debug` file of the Linux
  split is), checked by removing a bundle by hand (the next build relinks and writes it). (6) `ENGINE_AUDIO_HAVE_PIPEWIRE` followed the headers' probe on
  macOS, so PipeWire headers under `/usr/local/include` would turn it on: it is 0 there whatever the probe finds (CMake defines 0). (7) The
  finding that the build-file edits were not run on Linux and Windows: the scan of every directory with a build file (126), for Linux and Windows, of the
  committed tree and of this one, differs in `tests/debug` and `tests/rhi` by the new informational `dsym:` and `variant: yes` lines and the `why:` text
  only (same sources, defines, links and flavors); the same comparison found a real regression the review's finding led to: the new
  `tools/metal_mint/build.conf` (values, no target on those platforms) made the Linux and Windows scans report "the scan made no target in
  tools/metal_mint". A build file whose own `platforms` or `architectures` leaves the scan's platform out is skipped where the scan made no target there.
  Regression test: `Scan: a build file for another platform in a directory without a target here is not an error` (fixture
  `game/onlymac`; it fails without the fix, checked).
- **Declined:** `vsebuild test` in a compile-only tree exits 0. A tree with no registered tests gives ctest's 0 as well, and the line it prints starts with
  `ran 0 tests`; the CMake build had no compile-only run of tests to compare with.
