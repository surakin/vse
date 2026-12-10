# Our own build tool (`vsebuild`): design

Date: 2026-11-29. Status: approved by the user 2026-11-29; plan `plans/phase-29-build-tool.md`, Days 506-540. Phase: 29 (new; the first playable demo and every later phase move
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
| Programs | A source file that defines an entry point (`main`, `ENGINE_WINDOWED_PROGRAM`, `wWinMain`) is a program, named after its directory (a directory with several entry points names each after its file); on Windows every program links as a console program and `ENGINE_WINDOWED_PROGRAM`'s own linker pragma picks the GUI subsystem, as today (inventory engine #49). |
| Tests | In a test directory under `tests/`, the files without an entry point form its Catch2 executable (one per flavor), and each file with its own entry point (`main`, a crash child, a consumer program) is a program of its own, linked with the modules it includes; each test case's phase comes from `tests/phases.txt` as today. Catch2 cases are listed by running the executable with its list option, as `catch_discover_tests` does. Directories that build the same sources several times with different defines (`tests/engine_library`, 37 executables today; `tests/debug`, 9; parts of `tests/windows` and `tests/macos`) say so in a `build.conf`: those are real variant builds the layout cannot express. |
| Flavors | By default every library and test executable is built in every flavor its platform has (plain, asan, tsan on Linux and macOS; plain, asan on Windows). The few test directories with fewer today (`tests/foundation`, `tests/model_viewer`, `tests/shader_mint` plain only; `tests/docgen` and `tests/windows` without tsan) say so in one `build.conf` line. The `flavors` lines of `tests/phases.txt` keep checking the result (`test_phase_labels`). |
| Libraries | One static library per module of the module map, not CMake's 86 targets; where CMake splits a module today (`platform_input`, `renderer_reflection`, `renderer_passes`, `rhi_vulkan`, `ui_window`, `database_sqlite`, ...) the map gains a module for the part, so the split survives (the `renderer_reflection` split keeps `shader_mint` out of a cycle with the generated shaders; Day 508): the foundation's four CMake libraries become its map modules (`base`, `os`, `mem`, `log`, `containers`, `string`, `io`, `debug`, `settings`, ...). Backends no code includes (`rhi_backends`, the RHI backends a program links) come from a named rule: a program that links `rhi` links every backend the probes found, with the `ENGINE_RHI_HAVE_*` defines. |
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

`vsebuild install` writes the headers, the library (static or shared), an `engine.pc` file, and `EngineConfig.cmake` / `EngineConfigVersion.cmake`
as plain text, so a host that uses CMake can still `find_package(Engine)` (the names of today are kept, like `libengine`) (the tool does not need CMake to write them). The
`install_consumer` test consumes the package through `engine.pc` and the compiler; a variant that consumes it through CMake runs only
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
- The host package writes `EngineConfig.cmake` as text for CMake-using hosts (names kept: `find_package(Engine)`, `engine.pc`); the CMake consumer test runs only where CMake is installed.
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

## Details settled on the first day

### The build file in full

A `build.conf` is read with `settings::ConfigDocument`, so it follows the format of `docs/guide/settings.md` ("The file format"): `#`
and `;` comments, `[section]` headers, `key = value`, quoted or bare values, UTF-8, lines of at most 4096 bytes. Keys follow
`settings::Key`: lowercase segments of letters, digits and `_`, at most three segments. That shapes the file:

- **Top-level keys apply to the directory's target** (the one the scan made, or the one `kind` makes). `[variant.<name>]` and
  `[step.<name>]` sections declare more targets; `[test.<name>]` declares a non-Catch2 test whose command needs build paths;
  `[flavor.<name>]` (`plain`, `asan`, `tsan`) holds `defines`, `options` and `test_exclude_tags` for one flavor only.
- **A list is one value, its items separated by blanks.** Items with a blank in them are quoted as a whole value only when the list has
  one item; paths with blanks are not allowed in lists (none exist in the tree; a check refuses one). A list longer than one line
  continues in keys with a numeric suffix, read in order: `sources`, `sources_2`, `sources_3`, ... (the parser has no multi-line value,
  and a key written twice is a warning, so repetition is not the way).
- **Lists add, `sources` and scalars replace.** `defines` and `include_dirs` add to what the scan found; `sources` replaces the scan's
  file list for the directory; `exclude` removes files after either; a scalar replaces the scanned value.
- Paths are relative to the directory of the build file, `/`-separated on every platform; `${build}` is the target's build directory
  and `${source}` the repository root (the only two substitutions; nothing else is expanded).
- An unknown key, an unknown section kind, a missing file, a value of the wrong type or a key that does not apply to the section is an
  error with the file, line and column. A build file outside `third_party/` whose first non-blank line is not a comment is a warning.

| Key | Where | Value | Meaning |
|---|---|---|---|
| `kind` | top, variant | `library`, `program`, `test`, `module`, `compile_fail`, `none` | what the directory or variant builds; `none` stops the scan from making a target (a directory of headers or fixtures) |
| `name` | top, variant | identifier | the target's name (default: the module name, the directory name, or the variant's name) |
| `sources` | top, variant | list of globs | the source files, replacing the scan's list; `*` within a segment, `**` across segments |
| `exclude` | top, variant | list of globs | files removed from the sources |
| `defines` | top, variant, step | list of `NAME` or `NAME=value` | compile definitions (private to the target) |
| `public_defines` | top, variant | list | definitions also given to every target that links this one |
| `include_dirs` | top, variant | list of paths | private include directories |
| `public_include_dirs` | top, variant | list of paths | include directories also given to every target that links this one (a vendored library's API headers) |
| `links` | top, variant | list of target names | extra links the include graph cannot see (a vendored library linking another) |
| `system_libs` | top, variant | list of probe names | system libraries (`dl`, `pthread`, `m`, a `.pc` name, a framework as `framework:Foundation`) |
| `platforms` | top, variant, step | list of `linux`, `windows`, `macos` | the target exists only there |
| `flavors` | top, variant | list of `plain`, `asan`, `tsan` | narrows the default set |
| `options` | top, variant, flavor | list | compiler options beyond the zone's: for vendored code, and in `tests/` for a probe that needs them, with a comment saying why (a check refuses it elsewhere). Items with a dash go to every compiler but `cl`, items with a slash to `cl` only (Day 516); a flavor's come after the sanitizer's. `${source}` and `${build}` are replaced in them and in `defines` |
| `private_links` | top, variant | list of target names | links whose headers and defines reach only this target, not its dependents |
| `link_options` | top, variant | list | the target's own linker options |
| `linux_`/`windows_`/`macos_` + `defines`, `public_defines`, `include_dirs`, `public_include_dirs`, `system_libs`, `options`, `link_options`, `links`, `private_links` | top, variant | as the plain key | the list on that platform only |
| `plain_`/`asan_`/`tsan_` + `defines`, `options` | top, variant | as the plain key | the list for that flavor of the target only |
| `host` | top, variant | `on`, `off` | a program built with the host toolchain (the steps' programs) |
| `generated_sources` (also `linux_`, `windows_`, `macos_`) | top, variant | list of `${build}/...` paths | files steps write that the target compiles (`.S`, `.c`) or links as they are (`.obj`, `.o`) |
| `nojit_defines`, `nojit_public_defines` | top, variant | list | definitions only where the tree builds without the JIT compiler |
| `jit_arguments`, `target` | step | list, target name | arguments for `${jit_arguments}`; the target whose compiles wait for the step |
| `sanitize` | top, variant | `address`, `thread` | builds the target with that sanitizer whatever the flavor (`tsan_canary` in the plain tree) |
| `linux_sources`, `windows_sources`, `macos_sources` | top, variant | list of globs | files compiled only on that platform, when they cannot sit in a platform directory or carry a platform name |
| `test_exclude_tags` | top, variant, flavor | list of Catch2 tags | cases with those tags are not tests of this executable (or of this flavor) |
| `test_label` | top, variant | one label, or `none` | the label of the executable's tests in the plain flavor (default: the directory's name under `tests/`); asan and tsan tests carry the flavor's name instead |
| `test_labels` | top, variant | list | labels of every test of the executable, in every flavor (`crash`) |
| `test_suffix` | top, variant | words | added to every test's name, before the flavor's (`[portable]`, `[checks off]`, `[alloc count]`) |
| `header_check` | top, variant | list of globs | one generated translation unit per header, compiled into the target |
| `cases` | variant with `kind = compile_fail` | list of numbers | one compile per case with `CASE=<n>`, each a test that passes when the compile fails as expected |
| `language` | top, variant | `c`, `c++`, `objc++` | overrides the extension's language |
| `unity` | top, variant | `on`, `off` | `off` takes the target out of unity builds (the third step of `CLAUDE.md`'s unity rule, listed in `KNOWN-ISSUES.md`) |
| `unity_exclude` | top, variant | list of globs | single files taken out of unity batches (the `SKIP_UNITY_BUILD_INCLUSION` of today) |
| `program` | step | target name | the host program the step runs (built with the host toolchain) |
| `arguments` | step | list | its arguments; `${in}`, `${out}` and the two path substitutions |
| `inputs`, `outputs` | step | lists of paths | what the step reads and writes; outputs under `${build}` only |
| `run` | test | list | the command of a non-Catch2 test (the first item a target name or `${source}/...` script) |
| `phase` | test | number | the test's phase, if not from a `test:` line of `tests/phases.txt` |
| `labels`, `timeout`, `environment` | test | list, seconds, list of `NAME=value` | as the marker line below |

Example (`third_party/luajit/build.conf`, shortened):

```
# LuaJIT 2.1: two host programs generate the VM before the library compiles (replaces third_party/luajit/CMakeLists.txt).
kind = library
name = luajit
sources = src/lj_*.c src/lib_*.c
exclude = src/lj_vm*.c
public_include_dirs = src

[step.minilua]
program = minilua_host
arguments = dynasm/dynasm.lua -D JIT -D FFI -D P64 -o ${out} ${in}
inputs = src/vm_x64.dasc
outputs = ${build}/buildvm_arch.h
```

### The test marker line

A comment line in a test source: `// vsebuild: <item> <item> ...`, items from this list:

| Item | Meaning | Today |
|---|---|---|
| `soak`, `display`, `crash`, `docs` | the label | `LABELS` |
| `timeout=<seconds>` | killed after that long | `TIMEOUT` |
| `env=<NAME>=<value>` | an environment variable for the test (repeatable) | `ENVIRONMENT` |
| `will_fail` | passes when it fails | `WILL_FAIL` |
| `skip_return_code=<n>` | that exit code is a skip | `SKIP_RETURN_CODE` |
| `serial` | runs alone | `RUN_SERIAL` |
| `lock=<name>` | never at the same time as another test holding the lock | `RESOURCE_LOCK` |
| `pass_regex="<re>"` | passes when the output matches | `PASS_REGULAR_EXPRESSION` |
| `fail_regex="<re>"` | fails when the output matches | `FAIL_REGULAR_EXPRESSION` |
| `skip_regex="<re>"` | a skip when the output matches | `SKIP_REGULAR_EXPRESSION` |
| `soak_form` | also registers `"<case><suffix> [soak]"`, the one case run with `ENGINE_TEST_SOAK=1`, labelled `soak` | `engine_soak_catch_test` |
| `build_types=<list>` | the test exists only in those build types | tests registered in Release trees only |

Scope: a marker on the line directly above a `TEST_CASE` (or `TEMPLATE_TEST_CASE`, `SCENARIO`) applies to that case; a marker anywhere
before the first test case and not directly above one applies to every case of the file. Discovery matches markers to cases by the
source file and line that Catch2's `--list-tests --reporter xml` reports. A marker item the tool does not know is an error naming the
file and line. Tests that are not Catch2 cases take the same items as the `labels`, `timeout` and `environment` keys of a `[test]`
section or of their `test:` line. Properties the inventory (Appendix A) finds that are not in this table are added to it on the day that
meets them, not invented ahead.

### The state file

- `build/vse-<configuration>/.vsebuild/state`: a header line (format version, tool version), then one record per output: the output
  path, a 128-bit hash of everything that shapes the command (the command line, the tool version, the environment variables the
  toolchain reads, the response file content), and the inputs and discovered headers with their sizes and modification times (in
  nanoseconds where the file system has them).
- **A journal:** each finished command appends its record to `state.journal` (one write, then a flush), so a killed build keeps every
  command that finished. On a clean exit the journal is folded into `state`, written to a temporary file and moved over it with
  `io::WriteFileAtomic`. At start a journal left over is folded in first.
- **Damage never gives a wrong build:** a header that does not match, a truncated record or a record whose hash cannot be read discards
  the state (and the journal) with a warning, and the build reruns every command. A record is trusted only whole. (Day 513, from the
  review: the one exception is the journal's last record cut short, the shape a build killed during its write leaves; that record
  alone is dropped, as the one-write-then-flush rule intends. A discarded state is replaced on disk at once.)
- The format is the tool's private detail (text or binary decided on the executor's day), never read by anything else, and a new tool
  version may discard old state.

### The comparison's normalization

`vsebuild compare-cmake` puts both sides' commands into one form before comparing:

- Paths: absolute paths under the repository become `${source}/...`, under either build tree `${build}/...`; `..` and `.` are folded;
  the compiler's path is reduced to its family and version.
- Response files (`@file`) are read and expanded in place.
- Order: kept for `-I`/`-isystem`/`/I` (search order matters) and for libraries on link lines (link order matters on Linux); `-D`
  definitions are compared as a set (order only matters for a redefinition, which is reported as its own difference); warning flags
  are compared as a set.
- Dropped as build-system bookkeeping: object and dependency file names (`-o`, `-MF`, `-MT`, `/Fo`, `/Fd`), `-MD`/`-MMD`/`/showIncludes`,
  CMake's own definitions (`CMAKE_INTDIR` and similar), and the output name of a unity file.
- With unity off, each source is compared with its own command; with unity on, the comparison checks only that both sides compile the
  same set of sources with the same flags (the batches differ on purpose).
- Link lines are compared as, per executable or shared library: the set of object files (named by source path, whichever library they
  came in), the system libraries in order, and the link options other than paths.
- What is left is a difference: listed in `tools/vsebuild/cmake_differences.txt` with a reason, or fixed.

### Changes from the inventory

The inventory (`docs/superpowers/specs/2026-11-29-build-tool-inventory.md`, Appendix A) found these, and the design and day files
were changed on Day 506 to match what the CMake build really does:

- **Libraries follow the module map, refined:** where CMake splits a module into smaller libraries the map gains modules for them
  (above, "Libraries").
- **Windows subsystem:** console always, the source's pragma picks GUI (above, "Programs").
- **MSVC and SDK directories are passed as flags** (`/external:I` with `/external:W0`, `/imsvc`, `/LIBPATH:`), never read from the
  `vcvars` environment, in the bootstrap script and in the tool.
- **Split debug info** is `-g` plus `scripts/split-debug.sh`, not `-gsplit-dwarf`.
- **Only what CMake links is linked**; libraries found for their headers or loaded at run time stay unlinked.
- **The host package keeps its names**: `find_package(Engine)`, `engine::engine`, `engine.pc`.
- **The test layer is about twice what the plan assumed**: about 110 Catch2 executables and 87 programs with their own `main`, about
  240 non-Catch2 tests, output patterns on about 115 tests, skipped stubs, soak forms, configure-time compile-fail checks. The test runner
  is two days (519 Catch2 cases; 520 other tests and properties) and the phase is Days 506-538.
- **`engine.manifest` is not CMake's**: it moves out of `cmake/` on the deletion day instead of being deleted.

## Appendix A: what CMake does today

`docs/superpowers/specs/2026-11-29-build-tool-inventory.md`: about 420 rows from three passes over every `CMakeLists.txt` and
`.cmake` file, each with the day that replaces it, and a table of resolutions for the rows no day covered.

## Appendix B: speed

### CMake with Ninja, Linux (Day 506, 2026-11-29)

The Linux machine: 32 CPUs, clang 23.1.5 (the compiler the `linux` preset picks), GCC 16.2.1, CMake 4.5.1, Ninja 1.13.2; preset
`linux` (Debug, unity on, static, plain + asan + tsan), commit `8d7802f0`. Each figure is the median of three runs (all three in
brackets).

| Measurement | Time |
|---|---|
| Configure, fresh tree | 20.9 s (20.9, 20.8, 20.9) |
| Clean build after configure | 49.3 s (48.9, 49.5, 49.3) |
| No-change build | 0.05 s (19.5, 0.048, 0.050): the first build after a clean build is not empty and took 19.5 s (below) |
| One module file touched (`engine/spatial/static_bvh.cpp`) | 14.8 s (15.1, 14.8, 14.8) |
| A foundation header touched (`engine/foundation/containers/vector.h`) | 57.1 s (45.8, 61.3, 57.1) |

**Why the first build after a clean build is not empty (found on Day 515).** With `slangc` installed, `shaders/CMakeLists.txt`
declares the committed `shaders/*.spv.inc` and `*.refl.inc` files as outputs of the shader mint commands, which depend on
the `shader_mint` program and are not part of the default target. The clean build does not run them, but every compile that
includes a minted shader records the file in its depfile. The next build therefore reaches the mint commands through those
headers, finds each output older than `shader_mint` (linked during the clean build), runs every mint again (it writes the
same bytes, so the committed files only get new times) and recompiles every object that includes a shader. Reproduced on
2026-12-01 in a fresh `linux` tree: the clean build 49.9 s, the next build 33.0 s with 205 commands (`ninja -d explain`:
`output shaders/<name>.spv.inc older than most recent input tools/shader_mint/shader_mint`), the build after 0.04 s. Without
`slangc` there are no mint commands and the second build is empty. The speed comparison (Day 536) therefore takes CMake's
no-change build from the third build after a clean one, and measures `vsebuild`'s the same way; how `vsebuild` runs the
mint is Day 526's (its generated steps).

Size of that build: 1,288 build commands (`ninja -t commands`), 922 compile commands with unity on and 3,723 with unity off, 223
executables, 131 static libraries and 1 module library; ctest lists 12,489 tests (4,851 plain, 4,007 asan, 3,631 tsan).

The PC's and the Mac's CMake figures are recorded here on Days 533 and 534, before they switch; the `vsebuild` figures on Day 536.

### `vsebuild`, Linux (Day 536, 2026-12-09)

The same machine (32 CPUs, clang 23.1.5), commit `a15160db`, `vsebuild configure linux` (Debug, unity on, static) and
`vsebuild build --flavor all` (plain + asan + tsan, as the `linux` preset), a fresh tree for each clean build; median of three
(all three in brackets). Edits are a real change (one comment line appended, reverted afterwards). CMake's figures are those of
Day 506 above (commit `8d7802f0`, not measured again: CMake is no longer kept in step).

| Measurement | CMake + Ninja | `vsebuild` | Target | |
|---|---|---|---|---|
| Configure, fresh tree | 20.9 s | 0.94 s (0.93, 0.94, 0.95) | none | |
| Clean build | 49.3 s | 60.8 s (57.2, 60.8, 61.3) | within 10 percent | **not met** (+23 percent) |
| No-change build (the third build after a clean one) | 0.05 s | 3.2 s (2.62, 3.19, 3.33) | under 1 s | **not met** |
| One module file (`engine/spatial/static_bvh.cpp`) | 14.8 s | 12.8 s (12.8, 12.7, 13.3) | only its users | met in time; 182 commands ran |
| A foundation header (`engine/foundation/containers/vector.h`) | 57.1 s | 46.8 s (46.8, 46.4, 47.4) | none | faster |

The first build after a clean one took 11.6 s (11.6, 11.7, 11.0) and the second one 2.6 to 3.3 s; CMake's took 19.5 s (above).
Size of the build: 1,687 commands for `--flavor all` (CMake: 1,288, plus the commands `vsebuild` adds for the tests' helper
programs and the per-flavor objects it lists separately). Cause of the 11 s second build not examined.

**Where the time goes (profiles, Linux, 2026-12-10; replaces the first reading above, which blamed the stat calls).** Tools: phase
timestamps in a temporary build of the tool (not committed), `strace -f -T` for the system calls, `gprof` (`-pg`) for the
functions, a sampler of the compiler processes for the load over time. `perf` and `eu-stack` are not allowed here
(`perf_event_paranoid`, ptrace), so there is no sampling profile.

- **Clean build, 60.8 s: the first 10 s start no compiler.** The tool writes the generated files (the unity files, the
  response files, about 1,100) one at a time before running anything, and `io::WriteFileAtomic` calls `fsync` on each: 1,108
  `fsync` calls from one thread, 9.8 s (9 ms each), then 85 more (0.9 s) in the rest of the build. The load sampler shows 0
  compiler processes in the first 10 s, then 30 to 35 (the 32 jobs) until the last 15 s, when the program links run 50 to 60
  processes (a compiler driver and its linker each). Without those 10 s the clean build is about 51 s against CMake's 49.3 s.
  The commands are the same ones (`compare-cmake`: 4,411 listed, none unlisted): 1,690 commands, 1,495 s of command time, of which
  compiles 1,209 s, programs 278 s, archives 3 s.
- **No-change build, 1.4 s on an idle disk** (the figures of 2.6 to 3.3 s above were taken straight after a clean build, with
  gigabytes of dirty pages still being written; the same build takes 2.5 to 3.6 s then): state load 0.70 s (50 percent: the
  state file is 27 MB, 310,000 lines, 3,380 records of about 90 lines, each listing every header the compile read with its size
  and time; `gprof`: `SplitTabFields` and `MakeText`, character by character), state rewrite at the end 0.41 s (30 percent: `Compact`
  writes all 27 MB again although no command ran), scan 0.20 s (14 percent), plan 0.04 s, generated files 0.004 s, the
  up-to-date checks 0.03 s of wall time (32 threads) but 647,000 `stat` and as many `access` calls (about 380 headers per command, each
  asked again by every command that lists it), about 1.1 s of CPU. With disk writeback going on the load and the rewrite take
  1.7 s and 1.4 s.
- **Fixed the same day (2026-12-10).** The generated files are renamed into place without a sync (`WriteGeneratedFile`); the
  journal is appended to instead of written whole at every start, and `state` is not written when no command ran and no
  record was dropped; the state text is parsed and written in runs instead of by character. Measured again (median of
  runs, same machine and settings): **clean build 51.2 s** (CMake 49.3 s: +4 percent, target met; 53.6 s in the first run),
  **no-change build 0.47 s on an idle disk** (target under 1 s met; 0.63 s straight after a clean build once the build
  has settled). The one module file and the foundation header figures were not measured again.
- **A build settles only on the fourth run.** After a clean build the second runs 158 commands, the third 132 more (the
  `generate` steps: the shader and asset mints, which write the same bytes), and only the fourth runs none; the third took 9 s. The
  same as CMake's 19.5 s second build above. Not examined.
- **Not examined:** the 11 s second build after a clean one (CMake's 19.5 s above); the link phase's 50 to 60 processes against 32 jobs.

### The Mac, CMake and `vsebuild` (Day 536, 2026-12-10)

The Apple silicon Mac (Apple M6, 12 CPUs, macOS 27.2, Apple clang from the Command Line Tools, CMake and Ninja from Homebrew, on mains power),
commit `2fb06cf9` plus the two edits below. Debug, unity on, static, **plain flavor only** (the Mac's standing rule), a fresh tree for each
clean build, both tools in the same session one after the other. `arm64` is native; `x86_64` runs the compiler and the tests under Rosetta 2.
Edits are a real change (a comment line appended, reverted afterwards, the build run again before the next measurement). The CMake trees were
configured with the preset's variables in a scratch directory. A run of the same scripts earlier the same day, with less load on the machine,
gave `vsebuild` arm64 a clean build of 39.7 s and CMake 96.5 s (clean, a failing link included): the absolute times of this machine move by
a factor of two between runs, the ratios do not; the table is one session. Median of three where three were taken.

| Measurement | arm64 CMake | arm64 `vsebuild` | x86-64 CMake | x86-64 `vsebuild` |
|---|---|---|---|---|
| Configure, fresh tree | 21.9 s | 0.87 s | 17.8 s | 0.76 s |
| Clean build | 160.7 s | 80.0 s | 240.0 s | 72.0 s |
| First build after the clean one | 43.6 s | 8.8 s | 73.0 s | 2.1 s |
| No-change build (fifth build after a clean one) | 0.06 s | 2.4 s, **0.9 s after the fix below** | 0.08 s | 2.2 s, **0.9 s after the fix** |
| One module file (`engine/spatial/static_bvh.cpp`) | 36.3 s | 13.5 s | 62.1 s | 12.5 s |
| A foundation header (`engine/foundation/containers/vector.h`) | 163.3 s | 61.7 s | 195.2 s | 52.2 s |

Targets of the spec: clean build within 10 percent of CMake: **met** (about half of CMake's time on both architectures). One file rebuilds
only its users: **met** (faster than CMake). No-change build under 1 s: **not met at first (2.2 to 2.4 s), met after the fix** (0.85 to 1.08
s in six runs: at the edge, run to run it falls on both sides of 1 s). CMake's second build after a clean one took 43.6 s (arm64) and 73.0 s (x86-64) and its third none (cause not examined); `vsebuild`'s settled on the second to third.

**Where the no-change time went (profile with `sample`, arm64).** 75 percent of the wall time was `faccessat` and `stat` in the
up-to-date check (12.9 s of system time over 0.8 s of user time on the 12 CPUs): each command's record lists about 380 files, most of them the SDK's headers,
and every command asked the file system again for the same files; the other 25 percent was reading the 46 MB state file (`SplitTabFields`
and string copies). **Fixed:** a file that no command of the build writes is asked once per build and the answer kept (`Run::StampStillMatches`,
`tools/vsebuild/exec/executor.cpp`; a file a command writes is still asked every time, as it changes during the build): 2.3 s to
0.9 s. What is left is the comparison of the records across the threads and the state read; the 46 MB state is not made smaller.

CMake's `tools/vsebuild` target did not list `exec/clean.cpp` (added by Day 537): the first CMake runs of the day ended in a failed link; fixed
in `tools/vsebuild/CMakeLists.txt` (CMake is deleted on Day 539).

### The PC, CMake and `vsebuild` (Day 536, 2026-12-10)

AMD Ryzen AI 7 350 (16 logical CPUs), 64 GB, Windows 11, on mains power; MSVC 14.51, SDK 10.0.26100, CMake 4.4.3, Ninja
1.13.2. `windows-msvc` (Debug, unity on, static, plain + asan), a fresh tree for each clean build, both tools in one session.
Edits are a real change (a comment line appended, reverted afterwards, the build run until empty again). CMake at `b1bfb19d`;
`vsebuild` at the same commit with the four fixes below. Median of three (all three in brackets).

| Measurement | CMake + Ninja | `vsebuild` | Target | |
|---|---|---|---|---|
| Configure, fresh tree | 38.4 s (37.2, 38.4, 45.1) | 1.25 s (1.13, 1.27, 1.25) | none | |
| Clean build | 129.1 s (129.1, 131.1, 127.1) | 107.8 s (106.2, 107.8, 108.9) | within 10 percent | **met** (16 percent less) |
| No-change build | 0.18 s | 0.97 s (0.95 to 1.02, nine runs) | under 1 s | **met**, at the edge |
| One module file (`engine/spatial/static_bvh.cpp`) | 25.8 s (29.0, 25.8, 22.4), 117 commands | 14.9 s (14.8, 14.9, 14.9), 135 commands | only its users | **met**; faster |
| A foundation header (`engine/foundation/containers/vector.h`) | 101.8 s (98.8, 104.0, 101.8), 571 commands | 83.1 s (83.1, 83.5, 83.0), 709 commands | none | faster |

Both tools' second build after a clean one is empty here.

**What the first measurement found, and the fixes (the profile: phase timestamps in a temporary build of the tool).** The
first `vsebuild` run never settled: every build ran 299 commands, 27 to 33 s.

- A tree with a flavor left out is probed again, and MSVC never has ThreadSanitizer, so every build probed; each probe made
  the copy of the Vulkan headers anew, and everything that includes them was recompiled. A flavor the compiler never has no
  longer causes a probe, and a header is written only when it differs.
- The copies of the AddressSanitizer runtime DLLs (62) were not among the known outputs, so each build forgot their records
  and copied them again.
- The no-change build then took 2.4 s: 1.6 s in the scan, 1.3 s of it asking the file system about include candidates (on
  Windows each question opens the file). The answers are kept for the length of the scan, seeded with the files it has just
  listed: 1.33 s.
- The tool itself was built `/O1 /MDd`; with `/O2 /MD` (assertions kept) it takes 0.97 s (state load 0.34 to 0.13 s).

What is left of the 0.97 s: the scan about 0.5 s, the up-to-date checks 0.2 s, the state load 0.13 s, the plan 0.03 s.


**Day 538 (Linux, 2026-12-10; `vsebuild build --times` gives the parts).** Builds settle: the second and third builds after a clean one
ran 89 and 63 commands before (LuaJIT's generated headers were recorded as changed during the command that read them),
none after. The build state names each path once: 14.0 MB before, 5.5 MB after for the same tree. The scan reads files
on jobs and answers an absent include candidate from the listing: 164 ms before, 93 to 97 ms after. The no-change build,
by part (ms, median of three): configure 0, scan 94, plan 18, state load 50, commands 60, state write 1: 0.31 s in all,
against 0.33 to 0.48 s before (target under 0.7 s met on Linux). The state load is 50 ms where it was 44 (a path is copied
into each file of a record when read; the file is a third of the size).

**Day 538 (the PC, 2026-12-10, `windows-msvc`, plain + asan, mains power; `vsebuild` only).** Median of three (all three in
brackets): configure 0.92 s (0.92, 2.43, 0.89); clean build 98.5 s (104.6, 98.5, 98.3); no-change **0.56 s** (0.55 to 0.59, nine
runs; was 0.97 s); one module file 14.2 s (14.4, 13.8, 14.2), 135 commands; a foundation header 76.6 s (81.4, 76.6, 75.9). By
part (ms): configure 18, scan 230, plan 27, state load 46, commands 185, state write 1 (the scan was about 500). The state
file is 5.3 MB (was 17.8). The target under 0.7 s is met. In one of those three rounds the build after the clean one still ran
121 commands: `cl` reports headers with backslashes, so a header generated just before its reader was not recognized and
timing decided. With the paths normalized, eight clean builds in a row were each followed by a build that ran nothing
(before: three of eight clean builds were not).
