# Phase 29 — Our Own Build Tool (`vsebuild`)

**Status: planned (added 2026-11-29, the user; design approved and day files written the same day, Days 506-537). Next: Day 506.**

**Depends on:** Phase 12 (module layering: the module map and `module_deps_check`, which the build and the gate now share), Phase 6 (test scoping: phase labels, `tests/module_map.txt`, `scripts/test-phase.sh`, which the tool's test runner takes over), Phase 9 (the file layer), Phase 11 (the settings system's config-text format, used for `build.conf`), Phase 2 (the job scheduler the executor runs on), Phases 13 and 21 (the Windows and macOS builds it must reproduce), Phase 28 complete on Linux.
**Goal:** the project builds without CMake. `PLAN.md` assumption #8 always said CMake was temporary; the user's reason for doing it now: "I don't want to rely on cmake shenanigans for the future of the project." A bootstrap script compiles `tools/vsebuild` in one compiler command, the tool scans the source tree and decides by itself what to build, uses a `build.conf` where one is present, runs the build itself, and runs the tests with the selection rules of `CLAUDE.md`.
**Definition of done:** no CMake file is left in the repository (a gate keeps it so) and CMake and Ninja are gone from `BUILD.md`; a clean machine without CMake bootstraps, builds and tests everything on Linux, Windows and macOS; every configuration, flavor, unity mode and compiler the CMake build had is built; every test and gate that passed under CMake passes under `vsebuild` (the same test names, labels and results); CI runs on `vsebuild`; the speed report is in the spec and the user decided on the deletion after seeing it; the guide, the tutorial and the uncapped phase review are done.

Design: `docs/superpowers/specs/2026-11-29-build-tool-design.md`.

## Days

Setup and the tool's core (506-514), the comparison and the foundation (515), the vendored libraries (516-518), the test runner (519-520), the engine layers and programs (521-525), the CMake-script checks in C++ (526-529), install and editors (530), parity on Linux, the PC and the Mac (531-533), the switch, the speed report and the deletion (534-536), closing (537).

506. [Design Details, the CMake Inventory, the Baseline and Phase Setup](phase-29-build-tool/day-506-design-details-inventory-and-baseline.md)
507. [The Bootstrap Scripts and the Tool's Skeleton](phase-29-build-tool/day-507-bootstrap-and-skeleton.md)
508. [The Module Map and Include Graph Library; the Dependency Gate in C++](phase-29-build-tool/day-508-module-map-and-include-graph.md)
509. [The Scan, the Optional Build File and `vsebuild explain`](phase-29-build-tool/day-509-the-scan-and-build-files.md)
510. [Configurations and Compiler Discovery](phase-29-build-tool/day-510-configurations-and-compiler-discovery.md)
511. [Probes: System Libraries, SDKs and Feature Defines](phase-29-build-tool/day-511-probes-for-system-libraries-and-features.md)
512. [`os::Process` and the Compilers' Dependency Output](phase-29-build-tool/day-512-process-wrapper-and-dependency-output.md)
513. [The Executor: Job Graph, State and Incremental Builds](phase-29-build-tool/day-513-the-executor.md)
514. [Compile and Link Rules, Unity Builds, `compile_commands.json` and Self-Hosting](phase-29-build-tool/day-514-compile-link-unity-and-self-hosting.md)
515. [`vsebuild compare-cmake` and the Foundation Layers](phase-29-build-tool/day-515-compare-cmake-and-the-foundation.md)
516. [Build Files for the Simple Vendored Libraries](phase-29-build-tool/day-516-vendored-libraries-simple.md)
517. [libbacktrace, sentry-native with Breakpad, and the Crash Layer](phase-29-build-tool/day-517-vendored-libbacktrace-sentry-and-debug.md)
518. [LuaJIT: Host Steps and Generated Sources](phase-29-build-tool/day-518-vendored-luajit-host-steps.md)
519. [The Test Runner](phase-29-build-tool/day-519-the-test-runner.md)
520. [`test-phase.sh`'s Selection in `vsebuild test`](phase-29-build-tool/day-520-test-selection-in-vsebuild-test.md)
521. [`build_paths.h` and the Named Build Features](phase-29-build-tool/day-521-build-paths-and-named-features.md)
522. [The Middle Layers: Jobs, Platform, RHI, Renderer, Text, UI](phase-29-build-tool/day-522-layers-jobs-platform-rhi-renderer-ui.md)
523. [The Upper Layers: ECS to the C API](phase-29-build-tool/day-523-layers-ecs-to-engine-c.md)
524. [The Shared Engine Library, the ABI Check and the Library Tests](phase-29-build-tool/day-524-shared-engine-library-and-abi.md)
525. [Programs, Tools and the Generated Steps](phase-29-build-tool/day-525-programs-and-generated-steps.md)
526. [The Gates in C++ (Part 1) and the Gate Support Library](phase-29-build-tool/day-526-gates-in-cpp-part-1.md)
527. [The Gates in C++ (Part 2)](phase-29-build-tool/day-527-gates-in-cpp-part-2.md)
528. [The Test-Side CMake Scripts in C++ (Part 1)](phase-29-build-tool/day-528-test-scripts-in-cpp-part-1.md)
529. [The Test-Side CMake Scripts in C++ (Part 2)](phase-29-build-tool/day-529-test-scripts-in-cpp-part-2.md)
530. [Install, the Host Package, VS Code Files and clang-tidy](phase-29-build-tool/day-530-install-host-package-editor-files.md)
531. [Linux Parity: Both Build Systems, Every Flavor](phase-29-build-tool/day-531-linux-parity.md)
532. [Windows: `vsebuild` on the PC](phase-29-build-tool/day-532-windows-pc.md)
533. [macOS: `vsebuild` on the Mac](phase-29-build-tool/day-533-macos-mac.md)
534. [CI on `vsebuild` and the Switch](phase-29-build-tool/day-534-ci-and-the-switch.md)
535. [The Speed Report and the User's Decision](phase-29-build-tool/day-535-speed-report-and-the-users-decision.md)
536. [Deleting CMake](phase-29-build-tool/day-536-deleting-cmake.md)
537. [Docs, the Tutorial, the Closing Runs and the Phase Review](phase-29-build-tool/day-537-docs-tutorial-closing-runs-and-review.md)

## Decisions (the user, 2026-11-29)

- **CMake goes completely**: our build, the vendored libraries' CMake, the test layer (ctest, the labels, `test-phase.sh`'s selection), the presets, CI and the host package. "Of course until it's finalized both build systems would coexist."
- **Bootstrap by script and a single compile** (`bootstrap.sh`, `bootstrap.ps1`), then the tool rebuilds itself; no CMake, Make or Ninja to build it, no prebuilt binaries in git.
- **The tool scans the tree and decides for itself**; "by default the tool should not require a build file, but if it is there it should be used". The vendored libraries get one each.
- **Migration layer by layer, compared with CMake** file by file (`vsebuild compare-cmake`), tests run under both, until a switch day.
- **Editors:** `compile_commands.json` for now (the user mainly uses VS Code); "we will need IDE project generators at the end" (a later item, below).
- **Speed does not block the switch**, "but I want to see numbers at the end before a final decision": Day 535 measures and Day 536 waits for the user.

The calls made in the design (the user may overturn any) are listed in the spec under "My calls": the phase's place before the demo, the names `vsebuild` and `build.conf`, no Ninja or Make output, one library per module-map module, `build_paths.h`, test marker lines, the entry-point rule for programs, default flavors, the tool's own unity batching, the bootstrap compiling foundation files by name, `module_deps_check` sharing the build's graph, the comparison on every configuration, the host package's `vse.pc` and text `vseConfig.cmake`, the generated `.vscode` entries.

## Later items (not in this phase)

- **IDE project generators** (Visual Studio solutions, Xcode projects): the user, 2026-11-29: "we will need IDE project generators at the end. But we can live with compile_commands.json for now." Planned when the user schedules it.
- The Android, iOS and console configurations (future projects): the configuration shape (target, host toolchain, system root) is built for them; LuaJIT's host steps and the macOS architecture pair prove it.

## Notes and open questions

- None for the user now; Day 506 may start.
- The Windows (532) and macOS (533) days run on their machines; Linux work before them writes the Windows and macOS code paths and tests them from fixtures.
- During coexistence CMake stays the build `CLAUDE.md` names; from Day 534 `vsebuild` is.
