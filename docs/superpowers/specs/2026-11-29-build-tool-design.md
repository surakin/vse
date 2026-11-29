# Our own build tool (`vsebuild`): design

Date: 2026-11-29. Status: approved by the user 2026-11-29; plan `plans/phase-29-build-tool.md`, Days 506-537. Phase: 29 (new; the first playable demo and every later phase move
up by one).

## Intent

`PLAN.md` assumption #8 has always said CMake is temporary: "replace it with our own build tool under `/tools` — this is a stated
goal, not just an option". The user's reason for doing it now: **the project's future must not depend on CMake's quirks.** The
build grew to about 270 CMake files (8,200 lines of `CMakeLists.txt` of ours, 7,600 lines of CMake scripts in 82 `.cmake` files of
ours, 4,500 lines in the vendored libraries), and every later phase (the demo, the editor, the ports) would add to it.

Success is a repository with **no CMake left in it** (and no Ninja, which the presets use as the generator), where a fresh checkout
builds with a bootstrap script and our tool on all three machines, and every test, gate and flavor that passes today still passes.

## Goals

1. **CMake is gone completely** at the end of the phase: no `CMakeLists.txt`, no `.cmake` script, no `CMakePresets.json`, no
   toolchain file, not in `third_party/` either, and CMake and Ninja leave `BUILD.md`'s prerequisites. (The user's decision.)
2. **The tool decides from the source tree by itself.** A directory needs no build file; the tool scans the tree and infers modules,
   dependencies, platform code, programs and tests from the layout and the code. **A build file is optional anywhere; if one is
   present, the tool uses it** (to add to or override what the scan found). The vendored libraries are where one is always needed.
   (The user's decision.)
3. **Bootstrapped without any other build tool.** `bootstrap.sh` (Linux, macOS, Git Bash) and `bootstrap.ps1` (Windows) find a
   compiler and compile the tool in one compiler command from a single unity source; from then on the tool rebuilds itself like any
   other program. (The user's decision; option A of the bootstrap question.)
4. **The tool replaces the test layer too:** ctest, `catch_discover_tests`, the phase labels, `scripts/test-phase.sh`'s selection
   (`--affected`, `--all`, phases, flavors, soak, display, crash), `ctest -L docs`.
5. **Everything the CMake build does today keeps working**: the six presets' configurations, plain/asan/tsan flavors (plain/asan on
   Windows), unity on and off, both compilers per platform, warnings as errors, the static default and `-DENGINE_BUILD_SHARED=ON`
   (one shared library, hidden symbols, version script, `SONAME`, import library, install names, `@rpath`), the host install
   package, the ABI snapshot check, the shaders' optional `slangc` re-mint, docgen, the script API doc, the `linux-nojit` variant,
   `ENGINE_COMPILE_ONLY` (arm64 on an Intel Mac), split debug info and dSYM, the 82 CMake-script checks, CI.
6. **Cross-compiling is designed in:** a configuration names a target (platform, architecture), a compiler and a system root, so
   Android, iOS and consoles later add a configuration, not a redesign. Proven in this phase with the macOS arm64/x86-64 pair on one
   Mac.
7. **Editor support:** `compile_commands.json` (VS Code with clangd or the C/C++ extension, which the user mainly uses; clang-tidy),
   plus generated `.vscode/tasks.json` and `launch.json` entries for the build, the test command and every program.

## Non-goals

- **IDE project generators** (Visual Studio solutions, Xcode projects). The user: "we will need IDE project generators at the end.
  But we can live with compile_commands.json for now". Recorded as a later item in the phase file, not built in this phase.
- The Android, iOS and console configurations themselves (future projects); only the shape that admits them.
- A distributed or cached-across-machines build, remote execution, a package manager, fetching anything from the network.
- Changing what the build produces: the tool reproduces today's targets and flags; improving them is a separate change after the
  switch.

## Anti-goals (failure even if it "works")

- **Recreating CMake's trickery in another form**: a scripting language in build files, generator expressions, a macro layer. Logic
  that the layout cannot express lives in the tool as a named, documented, tested feature.
- **The tool calling CMake, or CMake calling the tool**, at any stage, including during coexistence (option C of the migration
  question, rejected).
- **Generating Ninja or Make files** for an outside executor: the tool runs the build itself.
- **A silent difference from the CMake build** during coexistence: every difference in a compile command, link command or test list
  is fixed or listed as intended, never ignored.
- **Build files appearing everywhere by habit.** A build file is written only where the scan cannot decide; each one carries a
  comment saying what it overrides and why.
- Breaking the engine's own rules inside the tool: it is engine code (no `std`, the wrapper modules, `os::CommandLine`, the file
  layer, the job system, warnings as errors, `///` docs for any public header it adds).

## Constraints

- Written in C++ on the engine's foundation (`engine/foundation`: containers, strings, `io`, `os`, `sync`, `log`, `settings`'s
  config-text parser) and the job scheduler (`engine/jobs`), not the crash-reporting layer (`foundation/debug` pulls in libbacktrace
  and sentry, which the bootstrap cannot build). It lives in `tools/vsebuild/`. The foundation's generated sources (Unicode tables)
  are committed, so the bootstrap compiles plain files only. `ARCHITECTURE.md` gains the module (tools layer).
- Bootstrap: one compiler command per platform over `tools/vsebuild/bootstrap.cpp`, a unity file that `#include`s the tool and the
  foundation and jobs sources it uses; no generated step before it. It names files, not CMake libraries: `foundation_settings` links
  the crash layer only because `settings.cpp` includes `debug/crash_state.h`, but the parser the tool needs (`settings/config_text.cpp`,
  `settings/key.cpp`) and `engine/jobs` include only base, containers, string and `debug/compiler.h` (a base-module header), so the
  bootstrap compiles them without the crash layer and no foundation code changes. The self-built tool links normally, crash layer
  included (it gets crash reports like every program). On Windows the script finds MSVC the way the toolchain files do
  today (vswhere, the registry; never a developer prompt; `feedback_cmake_finds_compilers`), and the tool reuses that discovery
  logic in C++.
- Every compile and link runs in its own process, on the job scheduler, with header dependencies from the compiler's own output
  (`-MD -MF` depfiles on Clang/GCC, `/showIncludes` on cl and clang-cl). The tool keeps its state (command hashes, dependency lists,
  output stamps) in the build tree; a changed command, input or header rebuilds what depends on it, and nothing else.
- Coexistence: CMake stays the build named in `CLAUDE.md` and `BUILD.md` until the switch day; `vsebuild` writes into
  `build/vse-<configuration>/`, never into a CMake tree.
- Three machines (Linux, the Windows PC, the Apple silicon Mac): each platform's days run on their machine; the deletion day waits for
  parity on all three.
- `module_deps_check` stays a gate (its planted fixtures, its allow list of known violations with the day that removes each), and
  the build and the gate share one library for the map and the include graph; the build stops on an edge the gate would fail that is
  not in the allow list. The map's `target` lines go (targets are the modules now) and its `syslib` lines name the tool's probe
  results instead of CMake imported targets.
- Existing gates keep their meaning. Those that read CMake (`module_deps_check`'s `target` lines and its scan of `CMakeLists.txt`,
  `test_phase_labels`, `test_phase_script*`, `scripts/tidy.sh`) move to what the tool knows.

## Approaches considered

### Bootstrap

- **A. Bootstrap scripts and a single compile, then self-hosting (chosen).** Seconds to build, nothing opaque in git, works on any new
  platform with a compiler.
- B. Committed prebuilt tool binaries: rejected (opaque binaries in git, a commit per tool change, nothing for a new platform).
- C. Bootstrap with Make or Ninja: rejected (swaps one outside build tool for another).

### Build description

- **The scan decides, an optional build file overrides (chosen by the user).** Offered first: A, a small declarative text format in
  every directory; B, C++ build descriptions compiled into the tool (`build.zig` style); C, Lua through the vendored LuaJIT
  (`premake` style, a bootstrap loop through LuaJIT's own build). The user chose none of them as the default: "I would rather have the
  tool scan the source tree and decide for itself", and "by default the tool should not require a build file, but if it is there it
  should be used". For the vendored libraries, option A (a small file beside each library) was chosen over B (each library's rules in
  C++ inside the tool).

### Migration

- **A. Layer by layer, compared with CMake (chosen).** The tool builds the foundation first, then each layer of `ARCHITECTURE.md`,
  then the vendored libraries, tests and programs. At each step CMake's `compile_commands.json` and the tool's are compared file by
  file after normalizing paths; tests run under both. Mistakes surface one layer at a time and CMake stays the main build until a
  switch day.
- B. Write the whole tool, then switch: rejected (every mismatch at once, on three machines).
- C. Hand targets over one by one with CMake calling the tool: rejected (ties the two together, the coupling the user wants to lose).

## The design

### What the scan infers

| Fact | Where it comes from |
|---|---|
| Modules and their files | `tools/module_deps_check/modules.txt` (`module <path> <name> <layer>`): the module map becomes shared by the gate and the build. A directory under `engine/` with no line is an error, as in the gate today. |
| Link dependencies | The `#include` edges between modules, resolved the way the gate resolves them (its include directories and longest-path rule); an upward edge or a cycle stops the build with the gate's message. The dependency gate and the build read the same graph. |
| System libraries | `syslib <prefix> <module>` lines of the module map plus probes (below): a module that includes `<wayland-client.h>` links `wayland-client`. |
| Platform code | `*/linux/`, `*/posix/`, `*/windows/`, `*/macos/` (the module map's `platform-dir` lines; `engine/rhi/dx12/` and `engine/rhi/metal/` too): compiled only for that platform. `.mm` files are Objective-C++ with ARC. |
| Programs | A source file that defines an entry point (`main`, `ENGINE_WINDOWED_PROGRAM`, `wWinMain`) is a program, named after its directory (a directory with several entry points names each after its file); `ENGINE_WINDOWED_PROGRAM` sets the GUI subsystem on Windows. |
| Tests | In a test directory under `tests/`, the files without an entry point form its Catch2 executable (one per flavor), and each file with its own entry point (`main`, a crash child, a consumer program) is a program of its own, linked with the modules it includes; each test case's phase comes from `tests/phases.txt` as today. Catch2 cases are listed by running the executable with its list option, as `catch_discover_tests` does. Directories that build the same sources several times with different defines (`tests/engine_library`, 37 executables today; `tests/debug`, 9; parts of `tests/windows` and `tests/macos`) say so in a `build.conf`: those are real variant builds the layout cannot express. |
| Flavors | By default every library and test executable is built in every flavor its platform has (plain, asan, tsan on Linux and macOS; plain, asan on Windows). The few test directories with fewer today (`tests/foundation`, `tests/model_viewer`, `tests/shader_mint` plain only; `tests/docgen` and `tests/windows` without tsan) say so in one `build.conf` line. The `flavors` lines of `tests/phases.txt` keep checking the result (`test_phase_labels`). |
| Libraries | One static library per module of the module map (the map's 76 modules), not CMake's 86 targets: the foundation's four CMake libraries become its map modules (`base`, `os`, `mem`, `log`, `containers`, `string`, `io`, `debug`, `settings`, ...). Backends no code includes (`rhi_backends`, the RHI backends a program links) come from a named rule: a program that links `rhi` links every backend the probes found, with the `ENGINE_RHI_HAVE_*` defines. |
| Compile options | By tree: `engine/`, `game/`, `tools/` get the production options (no exceptions, no RTTI, no stack protector, plus the warning options); `tests/` keeps exceptions for Catch2; `third_party/` gets only what its build file says (the vendored code keeps its own flags). The values are `cmake/EngineCompilerOptions.cmake`'s today, moved into the tool's configuration code. |

### What the code changes to fit the conventions

The scan cannot read a CMake variable, so facts that today live in `CMakeLists.txt` move into the code or into conventions:

- The asset, fixture and golden paths passed as defines (`RENDERER_DEMO_ASSET_DIR`, `SETTINGS_FIXTURE_DIR`, `ENGINE_RHI_GOLDEN_DIR`,
  `TEXT_TEST_FONT_FILE`, ...) come from one generated header, `build_paths.h`, with one name per path (the 67
  `target_compile_definitions` calls today; most are paths).
- Per-test facts (soak, display, crash labels, timeouts, environment, death tests, `WILL_FAIL`, `SKIP_RETURN_CODE`) are written in the
  test source, on a marker line the tool reads (`// vsebuild: soak timeout=600`; exact syntax decided on the spec day), or for a
  non-Catch2 test on its `test:` line in `tests/phases.txt`.
- Build variants (`engine_c_noimport`, the test extension, `ENGINE_C_UNLOAD_HOOK`, `linux-nojit`) become named features of the tool,
  each documented with what it sets.
- Feature defines (`ENGINE_RHI_HAVE_VULKAN`, `ENGINE_RHI_HAVE_DX12`, `ENGINE_RHI_HAVE_METAL`, `ENGINE_AUDIO_HAVE_PIPEWIRE`,
  `ASSET_MINT_HAVE_LUAJIT`) come from the tool's probes.

### The optional build file

- Name `build.conf` (the builder may rename it on the spec day), in any directory; it applies to that directory and below.
- Format: the settings system's config text (`settings::ConfigDocument`: `#` comments, `[sections]`, `key = value`), so no new parser.
- It can: list sources (replacing the scan for that directory), exclude files, add defines and include directories, set a target's
  kind and name, add a host step (LuaJIT's `minilua` and `buildvm`), and override any inferred fact. It cannot run code.
- Every vendored library gets one (13: catch2, freetype, libbacktrace, libogg, libpng, libvorbis, luajit, nlohmann_json, sentry_native
  with Breakpad, sqlite, stb_image, yyjson, zlib), written from the library's current CMake and checked against it.
- A build file outside `third_party/` starts with a comment saying what the scan got wrong and why the layout was not changed instead.

### Probes

The tool finds what CMake's `find_package` finds today, without CMake: compilers (clang, gcc, Apple clang, cl and clang-cl with the
Windows SDK), the sanitizer runtimes, the Vulkan SDK (`ENGINE_WINDOWS_VULKAN` AUTO/ON/OFF), `slangc` (optional), Wayland, X11 and its
family, PipeWire and ALSA, Apple frameworks. System libraries are found from their `.pc` files read by the tool itself (no `pkg-config`
binary), with plain library paths as the fallback. Results are cached in the build tree and shown by `vsebuild configure`.

### Configurations

The six presets become named configurations the tool ships with (`linux`, `linux-nojit`, `windows-msvc`, `windows-clang-cl`,
`macos-clang-x86_64`, `macos-clang-arm64`), each a compiler, a target platform and architecture, an optional system root, the
flavors and the defaults (debug, unity on). Options are the CMake options of today under the same meaning (`--shared`,
`--unity=off`, `--compile-only`, `--split-debug-info`, `--dsym`, `--force-debug-checks`, `--force-slow-checks`). A local file in the
build tree keeps a person's choices for that tree. A configuration is data in the tool's code, not a file format of its own.

### Commands

- `vsebuild configure <configuration> [options]`, `vsebuild build [targets]`, `vsebuild test [selection]`, `vsebuild clean`,
  `vsebuild install <prefix>`, `vsebuild compdb`, `vsebuild explain <file|target>` (what the scan decided and why: the first tool for a
  surprised person).
- `vsebuild test` takes `scripts/test-phase.sh`'s options and meaning (`--start-day`, `--affected`, `--all`, N, `--flavor`, `--soak`,
  `--display`, `--crashes`, `--dry-run`, `--since`) and prints the same final line (`ran X of Y tests (phases ...)`), so the day files'
  quoted lines keep their form. `tests/module_map.txt` and `CURRENT_PHASE` keep their roles. The rule "a CMakeLists.txt or `cmake/`
  changed means run everything" becomes "a build file or the tool changed". The script stays a thin wrapper until the switch, then
  goes.
- Each Catch2 test case runs in its own process, as under ctest (crash isolation, death tests, timeouts), in parallel on the scheduler;
  the output log lands where `test-phase.sh` keeps it today.

### The CMake-script checks

The 82 `.cmake` scripts of ours (gates under `tools/*/check.cmake`, test checks under `tests/**/*.cmake`, `shaders/check.cmake`,
`cmake/EngineFpCheck.cmake`, ...) are ported to C++ programs on the foundation, one by one, each keeping its allow list, messages and
test name, and each run against its own planted fixtures before the CMake version is removed. A shared gate support library (scan a
tree, read an allow list with reasons, fail on a stale entry) is written once.

### The host package

`vsebuild install` writes the headers, the library (static or shared), a `vse.pc` file, and `vseConfig.cmake` / `vseConfigVersion.cmake`
as plain text, so a host that uses CMake can still `find_package(vse)` (the tool does not need CMake to write them). The
`install_consumer` test consumes the package through `vse.pc` and the compiler; a variant that consumes it through CMake runs only
where CMake is installed and is skipped otherwise (it checks the host path, not our build).

### Verification during coexistence

- `vsebuild compare-cmake <cmake build dir>` normalizes both `compile_commands.json` files (paths, argument order where order does not
  matter, the response files) and lists every file whose command differs, every file only one side compiles, and every link line that
  differs; `tools/vsebuild/cmake_differences.txt` lists the intended differences with a reason each, and a stale entry fails, like the
  gates' allow lists.
- Library packaging differs on purpose (one library per module), so link lines are compared by what reaches each executable: the
  set of object files (named by source path) and system libraries, not the library names.
- Unity batches are the tool's own (deterministic: sorted paths, fixed batch size), not CMake's, so the compile comparison runs with
  unity off; with unity on, both builds must compile clean, and a new unity conflict is fixed by the `CLAUDE.md` rule (macros first,
  renames second, exclusion last) on the day it appears.
- The comparison runs for every configuration on its own machine (Linux, `linux-nojit`, MSVC and clang-cl on the PC, both macOS
  architectures on the Mac), each with its intended differences listed, before the switch day.
- **Speed is measured, not a gate** (the user: "speed should not block the switch. But I want to see numbers at the end before a
  final decision"). The spec day records CMake with Ninja on each machine: a clean build, a no-change build, and a one-file change
  (a `.cpp` deep in a module, a foundation header). The same three are measured for `vsebuild` after the switch day, on all three
  machines, and set side by side in a report. **The deletion day does not start until the user has seen that report and decided.**
  Targets to aim for, not to block on: a no-change build under 1 s, a clean build within 10 percent of Ninja, a one-file change that
  rebuilds only what depends on it.
- The test list of `vsebuild test --all --dry-run` must equal ctest's (`ctest -N` with labels) per flavor and machine.
- Each layer's day ends with both builds compiling that layer from the same tree, the comparison clean, and that layer's tests passing
  under both.

### Order of the work (outline; day files come next)

1. Spec day: the build file and test marker syntax, the state file, the scan rules written out, the comparison baseline captured from
   CMake on Linux.
2. Bootstrap scripts and the tool's skeleton (self-rebuild check: the bootstrapped and the self-built tool plan the same build).
3. The scan (module map, include graph, platform directories, programs, tests) and `vsebuild explain`.
4. Configurations, compiler discovery and probes (Linux first; Windows and macOS discovery written and unit-tested from fixtures on
   Linux, proven on their machines later).
5. The executor: job graph, depfiles and `/showIncludes`, the state file, command hashing, atomic outputs, interrupted-build safety.
6. Compile and link: static libraries, executables, unity translation units, flavors, the shared engine library.
7. `compile_commands.json`, the comparison, and the layers: foundation, then each layer up `ARCHITECTURE.md`.
8. The vendored libraries' build files (the simple ones, then libbacktrace, then LuaJIT's host steps, then sentry-native and Breakpad).
9. Generated files and steps: `build_paths.h`, shaders (committed outputs, optional `slangc`), docgen and the docs label, the script
   API doc.
10. The test runner and the port of `test-phase.sh`.
11. The CMake-script checks ported to C++.
12. Install, the host package, `.vscode` files.
13. The Windows days (MSVC, clang-cl, asan, D3D12, the Vulkan SDK, PDBs, the GUI subsystem) and the macOS days (Apple clang, ARC,
    frameworks, both architectures, the metallib route, dSYM, `@rpath`), each on its machine.
14. CI on `vsebuild`; the switch day (`CLAUDE.md`, `BUILD.md`, `docs/guide/building-and-testing.md`, the gates, `scripts/tidy.sh`);
    full parity runs in every flavor on all three machines.
15. The speed report (the three measurements, CMake and `vsebuild`, on every machine) and the user's decision; only then the deletion
    day (every CMake file, the presets, the toolchain files, CMake and Ninja from `BUILD.md`), then the phase's closing
    day (the guide and tutorial for the tool, the whole suite in every flavor, the uncapped review).

## Decided by the user

- CMake goes completely, vendored libraries and test layer included; the two coexist until the tool is final.
- Bootstrap by script and a single compile, no CMake, no prebuilt binaries.
- The tool scans the tree and decides; a build file is optional anywhere and used when present; vendored libraries get one each.
- Layer-by-layer migration with a CMake comparison.
- `compile_commands.json` (VS Code) now; IDE project generators later.
- Speed does not block the switch; the user sees the measured numbers before deciding on the deletion day.

## My calls (the user may overturn any)

- Phase 29, the later phases renumbered +1 (30 demo, 31 editor, 32 Unreal assets, 33 Blueprints, 34 parity), so the demo is not built
  on CMake.
- The name `vsebuild` and `tools/vsebuild/`; the build file name `build.conf` and the config-text format.
- The tool runs builds itself (no Ninja or Make output).
- The module map becomes the build's map as well as the gate's.
- Paths move from defines to a generated `build_paths.h`; per-test facts to marker lines in the sources.
- The host package writes `vseConfig.cmake` as text for CMake-using hosts; the CMake consumer test runs only where CMake is installed.
- `.vscode/tasks.json` and `launch.json` are generated, beside `compile_commands.json`.
- Configurations are data in the tool's code (the six presets), with a per-tree file for a person's choices.
- One library per module-map module; link comparison by object files and system libraries reaching each executable.
- In a test directory, a file with its own entry point is its own program; same-sources-different-defines variants and reduced
  flavor sets go in that directory's `build.conf`.
- Every flavor the platform has by default.
- The tool's own unity batching; the compile comparison runs with unity off.
- The bootstrap compiles the foundation files it needs by name; no foundation code changes for it.
- `module_deps_check` stays a gate sharing its map and graph library with the build.
- The CMake comparison runs on every configuration on its own machine before the switch day.

## Left to the builder

- The exact syntax of the build file keys and the test marker line, the state file's format, the normalization rules of the
  comparison.
- How the tool's own code splits into files and whether the scan, the executor and the test runner are separate libraries under
  `tools/vsebuild/`.
- Day boundaries and order within the outline above, as long as each layer is compared before the next and every day file meets the
  planning policy.
