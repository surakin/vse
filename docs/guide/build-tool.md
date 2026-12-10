# The build tool (`vsebuild`)

`vsebuild` is the engine's own build tool, under `tools/vsebuild/`. It is replacing the CMake build: while both exist, CMake is
the build that [building-and-testing](building-and-testing.md) describes, and `vsebuild` does only what this page lists. The
design is in `docs/superpowers/specs/2026-11-29-build-tool-design.md`.

What it will do, in short: scan the source tree and decide what to build from the layout (modules from the module map, programs
from their entry points, tests from the test directories), use a `build.conf` file where one is present, run the compiles itself,
and run the tests with the same selection rules and the same test names as today.

## Getting the tool: the bootstrap

The tool is built with one compiler command and no other build tool:

```
./bootstrap.sh                 # Linux and macOS: build/bootstrap/vsebuild
.\bootstrap.ps1                # Windows, from a plain PowerShell: build\bootstrap\vsebuild.exe
```

- `bootstrap.sh` uses `--cxx COMPILER`, else `$CXX`, else `clang++` if installed, else `g++` (on macOS the Command Line Tools'
  `clang++`; a `$CXX` may start with a launcher such as `ccache`), and writes to `--out FILE` (default `build/bootstrap/vsebuild`).
  It prints the command it runs. On Windows (Git Bash, MSYS) it refuses and names `bootstrap.ps1`.
- `bootstrap.ps1` finds MSVC with vswhere and the Windows SDK in the registry, as the CMake toolchain files do, and passes
  their include and library directories to `cl` as flags (`/external:I` with `/external:W0`, `/LIBPATH:`), clearing `INCLUDE` and
  `LIB` for the compile; it refuses to run in a Developer Command Prompt that names another MSVC or SDK (a warning only when an
  override chose the other one).
  `ENGINE_VS_INSTALL_DIR`, `ENGINE_WINDOWS_SDK_DIR` and `ENGINE_WINDOWS_SDK_VERSION` override what it finds. It embeds the
  engine's manifest (UTF-8 code page) with `mt.exe`.
- Both compile `tools/vsebuild/bootstrap.cpp` with the options of the engine's own code: C++20, no exceptions, no RTTI,
  warnings as errors. The tool itself is optimized (`-O1` with GCC and Clang; `/O2` and the release C runtime with MSVC), with
  its assertions kept.

`bootstrap.cpp` is one translation unit that includes every one of the tool's sources and exactly the engine sources the tool
needs, file by file; per-platform engine sources are in `tools/vsebuild/<platform>/bootstrap_<platform>.cpp` (on macOS
`bootstrap_macos.mm`, an Objective-C++ file `bootstrap.sh` passes as a second input of the same command, with ARC and the
frameworks the foundation links). The list is the one a static
linker would pull from the engine's libraries: `tests/vsebuild/bootstrap_sources.sh --print` computes it (compile every
foundation and job-system source, then follow strong symbol definitions from the tool's own objects), and
`bootstrap_sources.sh --check` (the test `bootstrap_sources_check`) fails, naming the file, when `bootstrap.cpp` misses a source
the tool needs, names one it does not, or leaves out one of the tool's own sources. The crash-reporting layer (`foundation/debug`) is never part of the bootstrap: it
needs libbacktrace and sentry, which the bootstrap cannot build.

While CMake and the tool coexist, the CMake build also builds `vsebuild` (`tools/vsebuild/CMakeLists.txt`) and its tests.

## Commands

```
vsebuild <command> [options]
```

| Command | What it does |
|---|---|
| `version` | prints the tool's version (`vsebuild 0.1.0`) and the compiler it was built with (`compiler: clang (...)`) |
| `help` | lists the commands, marking the ones not yet available |
| `configure` | chooses a configuration and its options for a build tree, finds the compilers, probes the sanitizers, the system libraries and the programs (below) |
| `explain` | what the scan decided about a target, a source or a directory, and why (below) |
| `build` | builds targets in a configured tree (below) |
| `compdb` | writes the tree's `compile_commands.json` (below) |
| `compare-cmake` | compares the tree's commands with a CMake build tree's (below) |
| `test` | builds test executables and runs their Catch2 cases, each in its own process (below) |
| `install` | installs the shared engine library, the public headers and the package files to a prefix (below) |
| `vscode` | writes the build, test and debug entries of `.vscode/tasks.json` and `launch.json` (below) |
| `clean` | removes what a build made and keeps the configuration (below) |

Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, an unexpected argument, an option of
another command); 69 the command is not available in this version; 2 `configure` cannot find what the configuration needs,
or `build`, `clean` and `test` cannot plan the build (an unknown target, a link to a target no build file makes, a flavor the tree does not
build) or find the tests (a build file or marker the scan cannot read, a source `tests/phases.txt` gives no phase); 1 a build failed, a test failed, `clean` could not remove a file, or `compare-cmake` found differences that are not listed; 130 a build was stopped (Ctrl-C);
`explain`'s own codes are below.

## Configurations and `vsebuild configure`

```
vsebuild configure <configuration> [options] [--root DIR] [--build-dir DIR] [--fresh]
```

A configuration is a target platform and processor, a compiler and defaults; the tool ships with six, the CMake presets
(`tools/vsebuild/configurations.cpp`):

| Configuration | Target and compiler |
|---|---|
| `linux` | Linux x64; Clang when `clang++` and `clang` are on `PATH`, else GCC (`--compiler=clang|gcc` picks; `CXX` and `CC` name the compilers when set and no `--compiler` is given) |
| `linux-nojit` | the same, with LuaJIT's JIT compiler left out by default |
| `windows-msvc` | Windows x64 with MSVC |
| `windows-clang-cl` | Windows x64 with `clang-cl` and `lld-link`, against MSVC's headers and libraries |
| `macos-clang-x86_64` | macOS x86-64 with Apple clang (under Rosetta 2 on Apple silicon), deployment target 13.3 |
| `macos-clang-arm64` | macOS arm64: native on Apple silicon, compile-only on an Intel Mac |

The tree is `build/vse-<configuration>/` under the root (or `--build-dir`). Its `vsebuild.conf` keeps the choices, in the
settings text format: a later `configure` with no options keeps them, one with options changes only those, and every command
run on the tree reads it. `configure` refuses a tree made for another configuration. `.vsebuild/configured.txt` holds what it
printed; `.vsebuild/probes/` the sanitizer probe programs; `.vsebuild/configure-cache` what the last `configure` found (below).

| Option | Meaning (the CMake option of the same meaning) |
|---|---|
| `--build-type debug\|release\|relwithdebinfo\|minsizerel` | the build type (`CMAKE_BUILD_TYPE`); `debug` by default |
| `--unity=on\|off` | unity builds (`ENGINE_UNITY_BUILD`); on by default |
| `--shared`, `--no-shared` | the engine as one shared library (`ENGINE_BUILD_SHARED`) |
| `--compile-only`, `--no-compile-only` | build and run nothing (`ENGINE_COMPILE_ONLY`); forced when the machine cannot run the target |
| `--split-debug-info`, `--no-split-debug-info` | Linux: split debug files (`ENGINE_SPLIT_DEBUG_INFO`) |
| `--dsym`, `--no-dsym` | macOS: dSYM bundles (`ENGINE_DSYM`); on by default |
| `--force-debug-checks`, `--force-slow-checks` (and `--no-...`) | `ENGINE_FORCE_DEBUG_CHECKS`, `ENGINE_FORCE_SLOW_CHECKS` |
| `--jit=on\|off` | LuaJIT's JIT compiler (`ENGINE_LUAJIT_JIT`) |
| `--windows-vulkan=auto\|on\|off` | Windows: the Vulkan backend (`ENGINE_WINDOWS_VULKAN`); `on` without a Vulkan SDK is an error |
| `--compiler=clang\|gcc\|auto` | Linux only |
| `--vs-install-dir`, `--windows-sdk-dir`, `--windows-sdk-version`, `--llvm-dir`, `--vulkan-sdk` | Windows: the overrides `ENGINE_VS_INSTALL_DIR`, `ENGINE_WINDOWS_SDK_DIR`, `ENGINE_WINDOWS_SDK_VERSION`, `ENGINE_LLVM_DIR`, `ENGINE_VULKAN_SDK` (also read from the environment variables of those names) |

The build-wide defines follow the build type: `ENGINE_BUILD_CONFIG="<build type>"` and `ENGINE_CRASH_HANDLER_DEFAULT` (0 in
`release` and `minsizerel`, else 1).

### How the compilers are found

`tools/vsebuild/toolchain/` finds the tools without CMake and without a developer prompt. It asks the machine through
`DiscoveryHost` (environment, files, directories, the registry, programs it runs), so the Windows and macOS rules are tested on
any machine against recorded ones (`tests/vsebuild/fixtures/toolchain/`).

- **Linux:** `clang++` and `clang` from the absolute `PATH` entries, else `g++` and `gcc`; the version from `--version` (GCC:
  `-dumpfullversion`); the archiver `llvm-ar` beside Clang (else on `PATH`), else `ar`; programs link through the compiler.
- **macOS:** Apple clang, `ar`, `dsymutil` and the SDK through `xcrun` (never a MacPorts or Homebrew `clang` first on `PATH`);
  `-arch`, `-mmacosx-version-min=13.3` and `-isysroot` on every compile and link. arm64 is compile-only unless the Mac runs
  arm64 (`sysctl hw.optional.arm64`, also from a tool under Rosetta 2). `vsebuild test` in such a tree (or one configured `--compile-only`) builds it, prints that it is compile-only and runs nothing.
- **Windows:** Visual Studio through `vswhere` (or `--vs-install-dir`), the MSVC version from
  `VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt`, the Windows SDK from the registry's `KitsRoot10` and its newest
  version with both `um/windows.h` and `um/x64/kernel32.lib`; `clang-cl` from Visual Studio's LLVM, the LLVM installer's
  registry key or `%ProgramFiles%/LLVM`, with compiler-rt's builtins of the newest `lib/clang/<version>`. The MSVC and SDK
  include directories are passed as system includes (`/external:I` with `/external:W0` for cl, `/imsvc` for clang-cl), the
  library directories as `/LIBPATH:`, never read from `INCLUDE` and `LIB`. A Developer Command Prompt whose `VCToolsInstallDir`,
  `WindowsSdkDir` or `WindowsSDKVersion` names another toolset stops `configure`, unless an override chose the mix (then a
  warning). The Vulkan SDK: `--vulkan-sdk`/`ENGINE_VULKAN_SDK`, `VULKAN_SDK`, then the newest `C:/VulkanSDK/<version>`.

A compiler older than the minimum of `BUILD.md` (Clang and clang-cl 18, GCC 13, Apple clang 17, cl 19.40) is refused with the
found and the needed versions. Where several versions are installed (SDKs, compiler-rt, Vulkan SDKs) the newest by number wins.

### Sanitizer flavors

`plain` always. `asan` and `tsan` where the compiler has them and a one-line program compiles and links with the flavor's
options (the CMake flavors' options); a flavor left out is printed with the reason (the compiler's first line of output). MSVC
has no ThreadSanitizer, and `clang-cl` never gets AddressSanitizer (its runtime libraries are not wired up), whatever a probe
says. A configure with a flavor a probe left out is probed again at the next build (a sanitizer runtime may have been
installed since); one the compiler never has does not cause that.

### System libraries, programs and feature defines

`tools/vsebuild/probe/` finds what a tree needs besides the compilers: exactly the system libraries the CMake build links, no
more (a library it only takes headers from, or loads at run time, is not linked).

- **Linux:** `wayland-client`, `xkbcommon`, `x11`, `xcursor`, `xi` and `xfixes` for `platform`, from their `.pc` files, and
  `-ldl` for the `os` module (its build file names `dl`) and `audio`. A package without a `.pc` file is looked for as `lib<name>.so` and its main header
  in the system's directories. The PipeWire and SPA headers (`pipewire/pipewire.h` under `pipewire-0.3`,
  `spa/param/audio/format-utils.h` under `spa-0.2`, in `/usr/local/include` or `/usr/include`) are optional: without them
  the PipeWire audio device is left out.
- **Every platform:** `m`, `dl`, `rt` and `pthread` are there to name (in a build file's `system_libs`). `m` links `-lm` on Linux and macOS
  and nothing on Windows; `dl` links `-ldl` on Linux and nothing on Windows and macOS, where the system library holds it. `rt` and `pthread` link `-lrt` and `-lpthread` on Linux and nothing elsewhere. A library named twice on a link line is written once, at its last place (a library comes after everything that uses it).
- **Windows:** the 18 system libraries of the CMake files (`wtsapi32`, `user32`, `bcrypt`, `advapi32`, `shell32`, `ole32`,
  `dbghelp`, `psapi`, `synchronization`, `gdi32`, `d3d12`, `dxgi`, `dxguid`, `avrt`, `ws2_32`, `iphlpapi`, `shlwapi`, `version`), looked for in the
  MSVC and Windows SDK library directories. With the Vulkan backend, the SDK's `Include/vulkan/` and `Include/vk_video/`
  headers (`*.h` only) are copied into `<tree>/vulkan_headers`, so its other headers stay
  off the include path. A header is written only when it differs from the copy (a rewritten one would recompile all that
  includes it); the copy is made again from nothing when the SDK has dropped a header.
- **macOS:** the frameworks (`Foundation`, `CoreGraphics`, `CoreServices`, `CoreFoundation`, `AppKit`, `QuartzCore`, `Metal`,
  `AudioToolbox`, `CoreAudio`, `CoreVideo`, `Carbon`) in the SDK. A build file names the ones a target needs in `macos_system_libs`
  (`macos_system_libs = AppKit QuartzCore`); a link line writes each as `-framework <name>`, a pair that is kept together when a
  framework repeats, and in CMake's order (the SDK, then the deployment target, after `-arch`).

A required library that is missing stops `configure`, every one named at once. The module map's `syslib` lines name the CMake
imported targets (`PkgConfig::WaylandClient`); the scan reads them as the probe names (`wayland-client`) through a table in
`probe/syslib_names.cpp`, and keeps a name the table does not know as written.

**`.pc` files** are read by the tool (no `pkg-config` program runs): `name=value` variables with `${name}` expansion (`$$` is
a `$`, `${pcfiledir}` the file's directory), the `Version`, `Cflags`, `Libs`, `Libs.private`, `Requires` and
`Requires.private` fields, a line ending in `\` continued on the next, arguments split by blanks with quotes and `\` as pkg-config splits them, and version requirements
(`=`, `!=`, `<`, `<=`, `>`, `>=`, compared number by number). The search path is each entry of `PKG_CONFIG_PATH`, then each
entry of `PKG_CONFIG_LIBDIR` when it is set (set to nothing, it leaves `PKG_CONFIG_PATH` alone), else the system's directories that exist, in this order: `/usr/local/lib/pkgconfig`,
`/usr/local/lib64/pkgconfig`, `/usr/local/share/pkgconfig`, `/usr/lib/x86_64-linux-gnu/pkgconfig` (Debian, Ubuntu),
`/usr/lib64/pkgconfig` (Fedora), `/usr/lib/pkgconfig` (Arch), `/usr/share/pkgconfig`. A package resolves as
`pkg_check_modules` uses it: the include directories of the package and of all its requirements, public and private; the link
items of the package and its public requirements, each package before the ones it requires and each library once, in its last
place. A `-l` name becomes the library file (`/usr/lib/libX11.so`, a shared library before a static one) from the package's
`-L` directories, then `/usr/local/lib64`, `/usr/local/lib`, `/usr/lib/x86_64-linux-gnu`, `/lib/x86_64-linux-gnu`,
`/usr/lib64`, `/lib64`, `/usr/lib`, `/lib`; a name found nowhere stays `-l<name>`. A missing requirement or one whose version
does not meet a requirement stops with the package and the file named.

**Programs:** `bash` (required; on Windows Git's: beside `git`, else under `C:/Program Files/Git/bin`, else on `PATH` but
never under the Windows directory, whose `bash.exe` starts WSL), and, optional, `git`,
`strip` and `nawk`/`original-awk` (Linux and macOS), the binary reader of the tests that check a built program's imports
(`readelf` on Linux, `link.exe` with MSVC, the `llvm-readobj.exe` beside `clang-cl`), `spirv-val`, and `slangc`.

**`slangc`** is `ENGINE_SLANGC` when set, else `C:/Tools/slang-2026.18.2/bin/slangc.exe` (Windows),
`~/tools/slang-2026.18.2/bin/slangc`, else on `PATH`. Its `-v` must answer a Slang version (`v2026.18.2`, `2026.18`) within
10 s, or it is refused (another program of that name exists); a version other than the one `BUILD.md` pins is noted, as its
minted shaders would differ from the committed ones. Without it, or in a compile-only tree, the committed shader outputs are
used and shaders are not minted again.

**Feature defines** follow from the probes, each on the target the CMake files set it on:

| Define | Target | When |
|---|---|---|
| `ENGINE_RHI_VULKAN_IN_BUILD=1` / `=0` | `rhi` | whether the Vulkan backend is built |
| `ENGINE_RHI_HAVE_VULKAN=1` (passed on to what links it) | `rhi_vulkan` | the Vulkan backend is built |
| `ENGINE_RHI_HAVE_DX12=1` | `rhi_backends` | Windows |
| `ENGINE_RHI_HAVE_METAL=1` | `rhi_backends` | macOS |
| `ENGINE_AUDIO_HAVE_PIPEWIRE=1` / `=0` | `audio` | Linux: whether the PipeWire and SPA headers were found |
| `ASSET_MINT_HAVE_LUAJIT=1` | `asset_mint` | always (LuaJIT is built on every platform) |

### Paths: `build_paths.h`

A program or a test that needs a path of the source tree or the build tree (a font, a fixture directory, the file of a program it starts)
includes `build_paths.h` and reads `vse::build_paths::<NAME>`, an `inline constexpr char[]`; no target passes a path as a compile
definition. Both build systems write the header from one table, `tools/vsebuild/build_paths.txt`, one header per flavor in
`<build>/generated/<flavor>/build_paths.h`, and give every target of ours (not `third_party/`) that directory as an include directory.

Each line of the table is `NAME kind value [wide] [prefix=TEXT]`:

| Kind | Value |
|---|---|
| `source <path>` | `<source root>/<path>` (`.` is the root) |
| `build <path>` | `<build tree>/<path>`; `{flavor}` is `plain`, `asan` or `tsan`, `{suffix}` is empty, `_asan` or `_tsan` |
| `program <target>` | the file of the target's plain build (a program a test starts is not sanitized); left out where no such target exists |
| `compiler` | the configured C++ compiler |
| `sdk` | the macOS SDK path, empty elsewhere |

`wide` also writes `NAME_W`, a `wchar_t` string of the same path (Windows tests start programs by wide paths); `prefix=` writes text before
the path (`suppressions=<file>` for a sanitizer option that is read before any code can join strings). Paths have forward slashes.
A path is named once; the C programs of the engine-library tests cannot include a C++ header and keep their paths as definitions.

A target that reads the file of a program or module by path names it in the build file with `uses = <target> ...` (`plain_uses`,
`asan_uses`, `tsan_uses` for one flavor): the target's compiles wait for the used target's plain build, which is built even when the
target does not link it.

### Named features

What CMake wrote as variables and per-target definitions is a named choice of the tool, listed here with what it sets:

| Feature | Chosen by | What it sets |
|---|---|---|
| debug checks, slow checks | `--force-debug-checks`, `--force-slow-checks` | `ENGINE_FORCE_DEBUG_CHECKS`, `ENGINE_FORCE_SLOW_CHECKS` for the tree |
| the checks-off tests | `defines = ENGINE_DEBUG_CHECKS=0 ENGINE_SLOW_CHECKS=0` of a `[variant]` | one executable with the macros defined off (`tests/debug/build.conf`) |
| JIT on or off | the `linux-nojit` configuration; `nojit_defines`, `nojit_public_defines` | LuaJIT built without its JIT compiler, scripts interpreted |
| the RHI backends | the probes (above) | `ENGINE_RHI_VULKAN_IN_BUILD`, `ENGINE_RHI_HAVE_VULKAN`, `ENGINE_RHI_HAVE_DX12`, `ENGINE_RHI_HAVE_METAL` |
| PipeWire, LuaJIT in the asset minter | the probes (above) | `ENGINE_AUDIO_HAVE_PIPEWIRE`, `ASSET_MINT_HAVE_LUAJIT` |
| a test variant | `[variant.<name>]` | a second executable of the same sources with its own `defines`, `sources`, `links` and `test_suffix` |
| a flavor's values | `[flavor.<name>]`, `plain_`/`asan_`/`tsan_` keys | `defines`, `options`, `test_exclude_tags` (and `linux_`/`windows_`/`macos_test_exclude_tags`), `uses` of one flavor |

The defines a target still carries are these (a build file lists them under `defines`): the checks and probe results above,
`ENGINE_FORCE_PORTABLE_INT128=1` (the portable integer test), `ENGINE_TEST_EXPECT_ASAN`/`TSAN` (the macOS build-definition tests),
and the per-test switches of the engine-library hosts, which are C programs.

### The configure cache

`.vsebuild/configure-cache` keeps the last `configure`'s results (the toolchain, the flavors, the probes) with every question
it asked and the answer it got: the environment variables it read, the files and directories it looked for, the content of the
files it read (`.pc` files, version files), the size and time of every program it ran, the registry values, what `xcrun`
answers from (`DEVELOPER_DIR`, `SDKROOT`, the `xcode-select` link) and `vswhere` (Visual Studio's instance directory), and the
tool's own executable. A later `configure` with the same choices asks the questions again and, when every answer is the same, uses the
results without running anything; otherwise it probes again and says which answer changed. A cache written by another tool
version, for other choices, damaged or cut short is not used, nor one whose tree left a sanitizer flavor out (a runtime
installed since would not show in any answer). `--fresh` ignores it.

## The module map and the include graph

The build tool and the dependency gate `module_deps_check` read the same module map, `tools/module_deps_check/modules.txt`,
through one library, `tools/vsebuild/graph/` (`ModuleMap`, `ScanIncludes`, `RunDepsCheck`). The map's directives are listed at
the top of the file and in `graph/module_map.h`; `system-include` and `platform-header` take wildcards (`*` any run of
characters, `/` included; `?` one character), matched against the whole include path, one alternative per line.

**What counts as an include.** A line that starts, after blanks, with `#`, blanks, `include` or `import`, blanks and a path
in quotes or angle brackets. Nothing else is interpreted:

- a commented-out include (`// #include "x.h"`) is not one, and neither is the text of a string;
- an include inside `#if 0`, a `/* ... */` comment or a platform `#if` still counts: the edge exists on some platform, which is
  what a layering rule must see;
- a line continuation is not followed.

**How a quoted include resolves.** The including file's directory first, then each `include-dir` in order; the result is
folded (`.` and `..`) and mapped to a module by the longest `module` line that is the file itself or a directory it is in.

**The gate.** `module_deps_check --root <tree> --modules <modules.txt> --allowlist <allowlist.txt> [--min-edges <n>]` prints
one `module_deps_check: <problem>` line per problem and a last line with the number of module edges found from includes;
exit 0 with no problem, 1 with problems, 2 when a file cannot be read, 64 on wrong arguments. The rules (upward, same-layer
and forbidden edges, platform directories and headers, unresolved includes, unmapped files and CMake targets, link lines,
system libraries, the allow list and its stale entries, cycles) are described in `graph/deps_check.h` and in
[building-and-testing](building-and-testing.md). On the tree it takes about 0.2 s.

## The scan

The scan reads the files on the job scheduler (each source for its entry point and includes, each build file) and puts the
results in the order of the listing, so it is the same at any thread count. A quoted include is resolved against the listing
of `engine/`, `game/`, `tools/` and `tests/`: a candidate path under them that the listing lacks is absent without asking the
file system; a path with a `.` or `..` part, in a `fixtures/` directory or outside those directories, or below a link to a directory, is asked (on Windows and
macOS, where case does not matter, so is a path that differs from a listed one only in case).

`vsebuild explain` shows what the scan decided; the rules are in `tools/vsebuild/scan/scan.h`. In short:

- **Sources** are the `.c`, `.cpp`, `.m` and `.mm` files under `engine/`, `game/`, `tools/` and `tests/` (never in a `fixtures/`
  directory). `.c` is C, `.cpp` C++, `.m` Objective-C and `.mm` Objective-C++, both with ARC. Headers are never compiled.
- **Platforms:** a file is one platform's when a directory of its path is `linux`, `windows` or `macos` (`posix`: Linux and
  macOS; `dx12`: Windows; `metal`: macOS; `vulkan`: Linux and Windows), or when its name ends in `_linux`, `_posix`, `_windows`
  or `_macos` before the extension or before `_test` (`io_windows_test.cpp`, `lsan_options_linux.cpp`).
- **Entry points:** a line starting with `int main(`, `int wmain(`, `int WINAPI wWinMain(` or `ENGINE_WINDOWED_PROGRAM(`.
  Windows programs link as console programs; the entry macro's own pragma picks the GUI subsystem.
- **Targets:** a module of the map without an entry point is a library (none when it has only headers). A module with entry
  points is one program per entry file, each linking `<dir>_lib`, the module's other files. Under `tests/`, each first-level
  directory makes a Catch2 test executable `<dir>_tests` of its files without an entry point and a program per file with one;
  `tests/support` would be the library `test_support`, but its build file makes none (its two sources register themselves
  with static initializers, which a static library would drop, so the tests that need them compile them); test targets
  include their own directory and `tests/support`; a test
  executable that runs death tests (it includes `debug/death_test.h` and calls `RunInChild`) gets
  `tests/debug/support/death_test_child.cpp`.
- **Links** follow the includes: every module a target's module includes, transitively, is linked through its library, and
  `explain` shows the include that caused each link. A module's `syslib` lines are its library's system libraries; a target that
  links `rhi` also links `rhi/backends`.
- **Flavors:** every flavor the platform has (Linux and macOS: plain, asan, tsan; Windows: plain, asan); vendored targets plain
  only.
- **Test markers:** `// vsebuild: <items>` lines in test sources (`soak`, `display`, `crash`, `docs`, `will_fail`, `serial`,
  `soak_form`, `soak_form_all`, `soak_label=`, `timeout=`, `env=`, `skip_return_code=`, `lock=`, `pass_regex=`, `fail_regex=`, `skip_regex=`, `stub=`, `build_types=`) are
  kept with their file and line; an unknown item is an error.

```
vsebuild explain <target | source | directory> [--root DIR] [--platform linux|windows|macos]
```

prints a target's kind, directory, module, zone, why it exists, flavors, sources, links with their reasons, system libraries,
defines, include directories and markers; for a source, the targets that compile it and why; for a directory, its targets. The
scan's errors and warnings follow on stderr. Exit status 0 when something matched, 1 when nothing did, 2 when the tree or the
module map cannot be read. A whole-tree scan takes about half a second.

## The build file

A `build.conf` is optional anywhere: with none the scan decides; one in a directory adds to or overrides what the scan made
there, and one in a directory the scan made nothing for (`third_party/`) makes a target of its own from its `sources`. Outside
`third_party/` it starts with a comment saying what the scan got wrong and why the layout was not changed (a warning otherwise).
The format is the settings system's config text ([settings](settings.md), "The file format"); a list is one value of
blank-separated items, continued in `sources_2`, `sources_3`, ... when it is long. An item that starts with a double quote runs to
the closing quote and may hold blanks (`arguments = --out "a b"`); inside it `\"`, `\\`, `\n` and `\t` are a quote, a backslash, a new line
and a tab, and a quote in the middle of an item (`NAME="text"`) is an ordinary character.

- **Top-level keys** describe the directory's target. Lists add (`defines`, `include_dirs`, `links`, ...), `sources` replaces
  the scanned files, `exclude` removes files, scalars replace. Paths and globs are relative to the build file's directory, or to
  the root with `${source}/`.
- In a directory with several targets, `sources`, `kind` and `name` are ambiguous (an error); the other keys apply to every
  target there.
- `[variant.<name>]` adds a target built from the same sources with its own keys (the section name is lowercase; `name`
  gives the target another, and a variant named like a target the scan made of the directory, such as the program of an entry file,
  takes its place); `[flavor.<plain|asan|tsan>]` holds `defines`, `options` and `test_exclude_tags` (also `linux_test_exclude_tags`, `windows_...` and `macos_...`: left out on that platform only) for one
  flavor; `[step.<name>]` and `[test.<name>]` declare host steps and non-Catch2 tests.
- **Platform keys.** `linux_`, `windows_` and `macos_` before `defines`, `public_defines`, `include_dirs`,
  `public_include_dirs`, `system_libs`, `options`, `link_options`, `links`, `private_links`, `sources` or `exclude` give the list on that
  platform only. `x64_` and `arm64_` before `defines` or `options` give it for that processor, and `macos_x64_` and `macos_arm64_`
  for that platform and processor (`x64_defines = LUAJIT_TARGET=LUAJIT_ARCH_x64`, `macos_x64_options = -mfma`); the processor
  of a tree is its configuration's. `plain_`, `asan_` and `tsan_` before `defines` or `options` give the list for that flavor of
  this target only (a `[flavor.x]` section reaches every target of the file). `macos_test_env` is `test_env` on macOS only.
- **Processor and macOS keys.** `architectures = x64 arm64` (in the top level, a `[variant]`, a `[step]` or a `[test]`) keeps the
  section for those processors only, as `platforms` does for platforms; a top-level one removes the directory's scan target from the
  others. `universal = on` (macOS) builds the target for x86-64 and arm64 at once: its compiles and its link name both `-arch`
  options (one fat binary), so it links no library of the tree (`drop_links`, as a library built for one processor cannot supply the other
  half). `dsym = on|off` says whether a macOS program, library or module gets a dSYM after its link (`dsymutil`; the demos and benches
  by default, the crash tests' executables by naming it): an earlier bundle is removed first, and with `--no-dsym` or a build
  without debug information nothing but that removal runs. A build file in another platform's directory (`windows/`, `dx12/`,
  `macos/` elsewhere) is not read as a description of the tree: its own platform reads it.
- **Test keys** (a Catch2 executable): `test_exclude_tags` (also in a `[flavor.x]` section) lists tags whose cases are not tests of it
  or of that flavor; `test_label` is the label of its tests in the plain flavor (the directory's name by default, `none` for
  no label), `test_labels` further labels in every flavor (`crash`), `test_suffix` words added to every test's name
  (`[checks off]`); `display_tags` names the tags of the cases that open a window (labelled `display` and run one at a time, as they
  share the desktop's input focus); `test_env` is `NAME=value` for every test of the executable (`{build}` is the build tree,
  `{label}` the label of the flavor's tests, `{soak}` is `-soak` in a soak form and empty otherwise: a pipeline cache directory
  of its own for each); `header_check = <globs>` generates one translation unit for each header the globs name, in the target's
  directory of the build tree (`header_check_<name>.cpp`), that includes only that header (its path under `engine/`), so a public
  header that does not stand alone fails to compile; see "Running tests".
- **Sources from elsewhere and links to leave out.** `more_sources` (and `linux_sources`, `windows_sources`, `macos_sources`) add files to
  the scanned ones, `${source}/...` for another directory; `exclude` runs after all of them (write `sources` before `more_sources`: `sources` replaces the list and drops what an earlier line added). `drop_links` names libraries the scan's
  include graph would link but the target must not (a test that compiles a tool's sources itself, not the tool's library).
  `private_system_libs` names system libraries (from the probes) whose include directories and defines reach this target only.
- **Programs, tools and the generated steps:** `zone = test` marks a tool that only tests use (it is built in the plain flavor of a
  test zone and may include third-party headers the production zone may not). A `[step.<name>]` runs a program target of the tree
  (`embed_text` puts a script into a source template, or with `--stage DIR` copies files beside the blobs a minter writes; `asset_mint` mints a blob) and names its `inputs` and `outputs`; a step whose
  outputs lie outside the target's own build directory is refused (the object paths would be shared across flavors). A `[test.<name>]`
  section's `program` may carry the flavor's suffix (`host_c_asan`) to run that flavor's executable; the marker `ctest_name=<name>`
  gives the test the name ctest shows when the section's name is too long for a key (31 characters), and `ctest_soak_name=<name>` makes
  it the soak form `<name> [soak]`. `test_labels = <label>` adds a label to a test target's cases in every flavor. `linux_items`, `windows_items` and
  `macos_items` add items on that platform only (the profile directories a program writes to are named per system).
- **Flavors of a program, build types, dropped links:** a program of `game/` or `tools/` is built in the plain flavor unless its build file
  says more (`flavors = plain asan`); the programs and tests of the test zone get every flavor. `drop_links` removes a library from what a
  target links whoever named it (the directory's `links` too). A `[variant.<name>]` that renames itself (`name = other`) or is
  `kind = none` also removes the target the scan made under `<name>`. In a `[test.<name>]` section the item `build_types=release,relwithdebinfo`
  lists the test only in a tree of those build types, and `no_dir_label` leaves out the label of the section's directory.
- **Steps that run when asked (`group`).** A `[step.<name>]` with `group = <name>` instead of `target` waits for nothing and nothing waits for it:
  `vsebuild build <name>` runs the group's steps, and a build of everything leaves them out. A step's arguments may name `${slangc}`,
  `${spirv_val}` (the programs configure found; a step that needs one that is missing is refused with the reason) and `${slangc_version}`
  (`v2026.18.2`). `shaders/build.conf` re-mints the shaders this way (`vsebuild build shaders`): `shader_mint --compile` runs `slangc`
  (SPIR-V, and the Metal build's reflection), checks the SPIR-V with `spirv-val` and writes `.spv.inc`, `.refl.inc` and, for a shader with a
  `.perm` manifest, `.perm.inc` under the build tree, equal byte for byte to the committed files; the DXIL and the Metal libraries stay
  with the machines that have their compilers. The directories `shaders` and `docs` are searched for build files as well.
- **The source gates are C++ programs** (`std_usage_check`, `file_access_check`, `config_access_check`, `cmdline_access_check`, `shared_unit_check`, `shared_state_check`, `platform_neutral_check`, `rhi_boundary_check`, `net_access_check`, `raw_new_check`, `container_use_check`, `abi_check`, `asset_boundary_check`, `json_boundary_check`, `luajit_boundary_check`, `sqlite_boundary_check`, `database_sql_check`, `docs_phase_check`, `signal_safety_check`, `settings_fixtures_check`, `ui_widget_style_check`; no `.cmake` script is left under `tools/`): each takes `--root <tree>` and the options its script took as `-D` variables, prints
  `error: <file>:<line>: <what>` per problem on the error stream and a count, and exits 0 (clean), 1 (problems) or 2 (a file could not be read); `tools/gate_support` holds what
  they share. Their tests are `[test.<name>]` sections of the gate's build file, listed by `vsebuild test` as ctest lists them (a section name is at most 31 characters: a longer test name is written `ctest_name=`). The tests of two tools are programs of their own (`crash_extract_check`, `asset_mint_check`): they run the tool through `os::Process` (its path comes from `build_paths.h`), check its exit codes and messages, and stop with a message at the first failed check. `abi_check` runs the C compiler and `nm` it is given, and `git show HEAD:abi/engine.exports` for the version rule; its tests of the built shared library are CMake's only for now. A gate reads a file list sorted by whole path, as `file(GLOB_RECURSE)` returns it, and the tags a script put in a line (`<SEMI>`, `<LB>`, `<RB>`) are read the same way by the gates that matched on them.
- **The checks of tests are C++ programs too** (no `.cmake` script is left under `tests/` or `shaders/` that a test runs): `backend_lists_check`
  (`--kind debug|audio|io|net|settings`: every function whose doc comment carries a `Backend:` label has a `### ` section in each platform's `BACKEND.md`, and no heading
  names a function without the label; `--kind window` checks the directories of `engine/platform` against their `BACKEND.md`, `--kind lifecycle` the RHI's lifecycle functions against `BACKEND-LIFECYCLE.md`), `cross_syntax_check` (`--kind debug|io|rhi|settings|types --triple <triple>`: the neutral headers compile with `clang++ -fsyntax-only` for another system, against the stand-ins of `tests/debug/cross_syntax/shim`; `SKIP:` without `clang++`), `demo_checks` (`--mode readme_current`: a demo's README holds the settings block of its `--help` golden file; `assets_current`: the committed textures are what the minter writes, twice the same; `settings_cli golden|regex|reproduce`: a demo's settings options on the command line, run with an environment of its own), `macos_checks` (`--mode autorelease_pools|validation_planted|cocoa_host`: runs a Metal test program and reads its output; `--mode header_apple_first|header_apple_last|header_planted|production_planted --root --compiler --work --flag...`: compiles every neutral foundation header as Objective-C++ beside AppKit, Metal and QuartzCore in both orders, and checks that a planted AssertMacros clash and a planted `try` are refused, with the compile line of `macos_production_probe`, a program of `tests/macos`; it builds everywhere), `phase_labels_check` (every test has exactly one phase label, each phase has the flavors the map lists, no map line is unused, no phase is above the current one; the tests come from a listing file, the lines `vsebuild test --list` prints, or from `ctest`; `--module-map` checks `tests/module_map.txt` against the tracked files), `expect_run` (the runner behind the demo and GPU tests: `--code <n|signal> --out <regex> [--skip-if] [--skip-no-display] [--forbid] -- <program> [arguments]`; exit 77 skips), `no_network_check` (`--kind elf|macho|coff`: a binary links no network or TLS library and imports no network
  function, read from `readelf`, `otool` and `nm`, or the import table; `--text <file>` takes the tool's output from a file), `engine_library_check`
  (`--mode abi_snapshot`, `abi_snapshot_update`, `option`, `h_coverage`, `tutorial_doc`, `ios_header`), `shaders_check` (`--mode check` re-mints
  every shader and compares it with the committed `.spv.inc`, `.refl.inc` and `.perm.inc` files, and with the `.dxil.inc` and `.metallib.inc` files where the
  machine has their compilers; `--mode portability` compiles every shader and permutation key to HLSL and Metal Shading Language; both look for `slangc`
  as configure does and print `SKIP:` without it) and `fp_flags_check` (no `-ffast-math`, `-ffp-contract=fast` or other contraction or reassociation flag
  in a compile command; `--compile-commands <file>` reads a tree's `compile_commands.json`, and the one entry that builds the contraction probe's control
  is the exception). `engine_library_check --mode option` reads the tree's own record of the choice (`vsebuild.conf` here, `CMakeCache.txt` in CMake) and the
  default the root build file declares. A test argument may name `${tree}` (the build tree's root) and `${exe:<target>}`, the file of that executable (or shared library) in the flavor its name gives (`debug_tests_asan`
  is the asan one); a test whose executable is not built is not listed.
- **`shared_links = <module targets>`** links a program against the shared library of a `module` target by its file, with the run-time search path of its directory (a program that is linked against the library, where a host loads it with `dlopen`); the program's link waits for the library.
- **The shared engine library** (`vsebuild configure --shared`): `shared_only = on` makes a target exist in a shared tree only (building
  it by name in another tree is refused), `whole_archive = on` links every library of ours that it reaches whole (nothing is dropped
  as unreferenced: a host reaches the modules at run time), and `exports = <file>` writes the export list from `abi/engine.exports`
  beside the objects (a version script on Linux, a symbol list on macOS, a `.def` on Windows) and names it on the link line. In a
  shared tree every library of ours is compiled position independent and with hidden symbols. `include/engine/build.conf` makes
  `engine` this way, in every flavor (`libengine.so`, `libengine_asan.so`, `libengine_tsan.so` under `include/engine/` of the build
  tree). The library file has no version suffix (`vsebuild install` writes the versioned name) and carries its soname, with a symlink of that name beside it in the tree (Linux and macOS: a program linked against the library asks the loader for the soname); its exported symbols equal CMake's and `tools/abi_check`
  accepts it (`tests/vsebuild/compare_cmake_check.sh` checks both on a CMake shared tree).
- **`kind = compile_fail`** (a `[variant]`) is a check that its `sources` are refused: `cases` lists numbers, and each source and
  case becomes a test, `<directory>_<source>_case_<n>`, labelled `compile_fail`, that runs the C++ compiler with `-fsyntax-only
  -DCASE=<n>`. Case 0 is the control and must compile; every other case must fail with an error in the output. No library or
  object is built. They run where the compiler is GNU-like (not with `cl`).
- **`private_links`** link a library whose headers and defines reach only the target that names it, not that target's
  dependents (the crash layer's vendored libraries: only `debug` sees them). The library is still on the link line.
- **`link_options`** are the target's own linker options (`-Wl,--wrap=malloc`; `/STACK:8388608` for `link`).
- **Host programs and steps.** `host = on` builds a program with the host toolchain (the target's own on a native build); `[step.<name>]` runs
  one: `program` (a target name), `arguments`, `inputs` (relative to the build file's directory, or `${source}/...`), `outputs` (`${build}/...`, the
  build file's directory in the build tree), `target` (the target whose compiles wait for the outputs) and `platforms`. In `arguments`, `${in}` and
  `${out}` stand for the inputs and outputs (one argument each), `${dir}` for the build file's source directory, `${source}`, `${build}`, and
  `${jit_arguments}` for the step's `jit_arguments` where the tree builds the JIT compiler (nothing otherwise). A step runs again when its program,
  an input or its arguments change. A target lists what steps write for it in `generated_sources`: `.S` and `.c` files are compiled, `.obj` and `.o`
  files are linked as they are; `include_dirs` and `public_include_dirs` may start with `${build}/`. `nojit_defines` and `nojit_public_defines` apply
  only where the tree builds without the JIT compiler. A program whose sources and libraries are all C is linked by the C compiler.
- **Defines and options may name `${source}` (the root) and `${build}` (the target's build directory).** A define may also name `${file:<target>}`, the absolute file the target links to in the flavor being compiled
  (the shared library and the plugins a host loads; a target without that flavor gives its plain file), and `${filename:<target>}`, its name alone.
- **`options` are the target's own compiler options** (vendored code, test probes): the ones written with a dash go to every
  compiler but `cl`, the ones with a slash to `cl` only, so a library writes `-w /w` once. A prefix narrows an option: `c:`
  (C files only), `cxx:` (C++ only), `gcc:` (GCC only), `notgcc:` (not GCC), combinable (`c:-std=gnu11`). A target's own
  `-std=c++N` (`/std:c++N` for `cl`) replaces the default C++ standard. `.S` files are assembly, compiled by the C compiler;
  `.cc` is C++. They come after the zone's
  options and before the sanitizer's; a flavor's `options` come after the sanitizer's.
- **A vendored library** (`third_party/`) gets no options of the engine's and is never merged into unity files; its
  build file is its whole description (`sources`, `name`, `public_include_dirs`, `public_defines`, `links`, `flavors`).
  Built once, in the plain flavor only, it is linked into every flavor of what uses it. A test executable links
  `Catch2WithMain` when a build file makes that target.
- Every key, its meaning and its section are in `docs/superpowers/specs/2026-11-29-build-tool-design.md` ("The build file in
  full"). A problem is reported as `<file>:<line>:<column>: <what>`.

The tree's build files so far, each saying why in its first comment:

| Build file | What it adds |
|---|---|
| `tools/vsebuild/build.conf` | keeps the bootstrap files out of the tool's own sources |
| `engine/foundation/debug/build.conf` | the include directories and define of the crash layer's vendored libraries |
| `engine/foundation/os/build.conf` | `dl` (`os::LoadLibrary`) |
| `tests/foundation/build.conf` | two executables, `foundation_tests` (the file-layer and window tests, plain only) and `foundation_base_tests` |
| `tests/types/build.conf` | `types_tests_portable`, the same cases with the portable 128-bit integer (Linux and macOS) |
| `tests/io/build.conf`, `tests/settings/build.conf` | leave out `cross_syntax/` (compiled by other tests for other targets); the settings tests' fixture directory and `tests/io` helpers |
| `tests/support/build.conf` | makes no library (above) |
| `tests/<layer>/build.conf` (ecs, spatial, storage, database, net, asset, animation, physics, audio, script, scene, model_viewer) | the sources, includes and links a test needs beyond the scan (`more_sources`, `drop_links`, `private_system_libs`), the executables of their own (`net_tests_sockets`, `asset_tests_sockets`, the physics probe variants), the ECS `compile_fail` cases, the sanitizers' option files |
| `third_party/<library>/build.conf` | the vendored libraries (`catch2`, `zlib`, `libpng`, `libogg`, `libvorbis`, `yyjson`, `sqlite`, `stb_image`, `freetype`; `nlohmann_json` is header-only and makes no target): the targets `Catch2`, `Catch2WithMain`, `zlib`, `png`, `ogg`, `vorbis`, `yyjson`, `sqlite3`, `stb_jpeg`, `freetype`, in the flavors CMake builds them in |

## The compilers' dependency output

`tools/vsebuild/deps/` reads which headers a compile used: `ParseDepfile` reads the Make-syntax file Clang and GCC write with
`-MD -MF` (continuations, escaped blanks and `#`, `$$`, several targets, the empty rules of `-MP`, Windows drive letters), and
`ParseShowIncludes` takes MSVC's `/showIncludes` lines out of a compile's output, with a prefix that depends on the compiler's
language and is found once by `DetectShowIncludesPrefix` from a probe compile, as Ninja does.

## The executor

`tools/vsebuild/exec/` runs a build. A `BuildGraph` holds the commands (`BuildNode`: the command line, inputs, order-only
inputs, outputs, how its headers are reported, temporary outputs to rename, extra text for its hash); `Finalize` links each
input to the command that writes it and refuses two commands writing one file and a cycle, naming the commands on it in build
order from the one added first (`a cycle: 'P' -> 'Q' -> 'R' -> 'P'`). A node with no command is a group: it runs nothing,
and its outputs are names other nodes wait for, not files.

`RunBuild` runs a finalized graph on the job scheduler, at most `jobs` commands at once (the number of processors by
default; the calling thread runs commands too), the node with the longest remaining chain of recorded durations first.
Each command runs as its own process with its standard output and error in one file under the state directory, printed
whole when it ends (never interleaved with another command's output); `--verbose` prints each command line first, and on a
terminal a one-line counter (nodes ended of all nodes, and the command starting) is rewritten in place.

- **Up to date:** a node is not run again when its record in the build state has the same hash (two 64-bit FNV-1a hashes
  of the tool version, the command line, the input, output and rename lists, the dependency style and the node's extra
  text: the caller puts there what else shapes the command, such as the environment variables the toolchain reads), every
  input and header it recorded has the size and modification time it recorded (a file recorded as absent is still absent)
  and every output exists. A command that leaves its output untouched leaves the readers of that output up to date, as
  Ninja's `restat` does, because the readers compare the output's time with their own record.
- **Headers:** read after the command from its depfile (removed before the command and after it is read) or from its
  `/showIncludes` lines, which are taken out of the output printed. A header modified after the command started (or in
  the 20 ms before, for file systems whose times lag the clock) may have been read before the change, so it is recorded
  so that the command runs again next time. A header that a command of the same build wrote, and that command had ended before this one
  started (a generated header), is not read before a change, whatever its time: it is recorded as it is.
- **Failure:** a failed command's outputs and temporary files are deleted, so the next build runs it again; the message
  is `FAILED:` with the description, the full command line (quoted for a POSIX shell), the command's output and the exit status. After `keep_going`
  failures (1 by default; 0 never stops) no command is started; what waits for a failed command is skipped. An input that
  is missing when its command would start fails the command and names the file.
- **Renames:** a command that writes a temporary name has its output renamed to the final name only when it succeeds.
- **Stopping:** while a stop flag is set (`InstallInterruptHandlers` sets it on Ctrl-C or `SIGTERM`), running commands are
  killed and their outputs deleted, and nothing more starts; every command that finished is kept. A command that fails
  while the flag is set counts as stopped, not failed (on Windows the console sends Ctrl-C to the commands too). A second Ctrl-C ends
  the tool at once with status 130, without waiting for its children, which may run on and leave their outputs.

### The build state

`<state directory>/state` holds one record per command (by its first output): the hash, the last duration, and each input
and header with its size and modification time in nanoseconds. A file is named by the number of its path, and the path is
written once, in the first record that lists it (about 380 headers per compile, most of them the same system headers in every
record); `state` and `state.journal` each number their own paths. Each finished command appends its record to
`state.journal` (one write, then a flush), so a build that is killed keeps every command that finished; a journal left
over that reads to its end is appended to when the next build starts (a cut-short or damaged one is written again from the records loaded), and at the end the records are written to `state` (renamed over it, so a
reader sees the old file or the new one) and the journal removed. A build in which no command ran and no record was dropped
does not write `state` at all. The unity and response files the tool writes before a build are renamed into place without
being synced to the disk (a clean build writes about 1,100 of them; a sync each took 10 s in all). Each record ends with a checksum. A header that does not match, a record cut short or a checksum that does not
match discards the state and the journal with a warning, and every command runs again, except a journal whose last record
was cut short (a build killed while writing it), which loses that record only. A state from another version of the tool is
discarded with a note. A discarded state is replaced on disk at once, so a build stopped before it ends keeps its journal.
The format is private to the tool.

A build told every output its tree can produce (`vsebuild build` always is: the outputs of every target in every flavor the
tree builds) drops the records of any other output when it writes the state, so the state does not keep the records of
removed sources and targets. A graph run without that list keeps every record.

## Building: `vsebuild build`

```
vsebuild build [target...] [--config NAME | --build-dir DIR] [--root DIR] [--flavor plain|asan|tsan|all]...
               [--jobs N] [--keep-going N] [--verbose] [--dry-run] [--plan-digest]
```

The tree is `build/vse-<configuration>` under the root (`--config`, the platform's first configuration by default:
`linux`, `windows-msvc`, or the macOS one of the processor), or `--build-dir` (with `--config` as well, the tree must be of
that configuration); it must have been configured. The command
reads the tree's choices and asks the machine again when the configure cache is stale (another tool binary, a compiler or
library that changed; the tree's `vsebuild.conf` and description are rewritten only when they change), scans the source
tree for the configuration's platform, and plans:

- **Targets:** those named, with everything they link, each a flavor suffix allowed (`io_tests_asan`); none named builds
  every target of the flavors asked (compile-fail targets are the test runner's). `--flavor` (repeatable) gives the flavors of
  the targets named without a suffix, `plain` by default; a named target that lacks a flavor named is refused. `all` is
  every flavor the tree builds, each named target in those it has. A library a target
  links is built in the target's flavor when it has it, else plain (vendored code built once).
- **Compiles:** one per translation unit. With unity builds on (the default; never for a loadable module) a target's sources
  of one language, sorted by path, are batched 16 to a file `<build>/<dir>/<target>.dir/unity_<n>_<lang>.<ext>` that
  includes them by absolute path; a file is written only when its contents change, so an unchanged batch compiles nothing,
  and a source added at the end of the order leaves the earlier batches as they were. A source matched by the build file's
  `unity_exclude` compiles alone. Objects are `<target>.dir/<source path>.o` (`.obj` on Windows).
- **Options:** the CMake build's, in its order. GCC-like compilers: the defines (the tree's, the target's, its public ones
  and those of what it links, the feature defines of its probes), the include directories (the build file's, then the
  module map's `include-dir` lines its sources' quoted includes are found through, transitively, in map order (also
  for headers outside the scanned trees: `shaders/`, `include/`, `third_party/`), then those
  its links export and its system libraries' directories), the build type's options, `-std=c++20` for C++ and
  Objective-C++, the toolchain's own, the engine's warnings and floating-point options for code that is not vendored, no
  exceptions, RTTI or stack protector for engine, game and tool code (tests keep them for Catch2), ARC for Objective-C on
  macOS, the flavor's sanitizer (or the target's own `sanitize`), `-fPIC` and hidden visibility in the shared build, the
  target's `options`, then `-MD -MT <object> -MF <object>.d`. MSVC and clang-cl: `/nologo`, `/TP` or `/TC`, the defines and
  directories, `/Zi /FS`, the build type's, `/std:c++20`, `/utf-8` and the engine's `/W4 /WX /wd4324` and defines,
  `/fp:precise` (clang-cl: `/clang:-ffp-contract=off /clang:-fno-fast-math`), `/EHs-c- /GR- /GS-` or `/EHsc` for tests,
  the ASan options (MSVC only), and `/showIncludes`.
- **Archives:** `llvm-ar`/`ar qcs` (or `lib.exe /OUT:`) into a temporary name renamed over the library when the archiver
  succeeds (a GNU archiver adds to an existing archive; the temporary is removed before each run).
- **Links:** the objects, then the libraries the target links, each before the libraries it uses (grouped with
  `--start-group` on Linux only when two need each other), then the system libraries its probes found, then the
  toolchain's own (clang-cl: compiler-rt's builtins). Every Linux link has `-Wl,--build-id`; a module links with `-shared`
  (`-dynamiclib` on macOS, `/DLL` on Windows); a Windows program links as a console program (`ENGINE_WINDOWED_PROGRAM`'s
  linker pragma picks the GUI subsystem) with `/DEBUG:FULL`, and `mt.exe` embeds `cmake/engine.manifest` after the link. A program of the
  ASan flavor linked with MSVC has the two ASan runtime DLLs of the compiler's directory copied beside it (the build's own copy step, once
  for each directory), where the program loads them from.
  With `--split-debug-info` on Linux, the programs under `game/` are split by `scripts/split-debug.sh` after the link
  (`<program>.debug` beside it); an edited script splits them again.
- **Response files:** a command line longer than 8,000 characters on Windows (100,000 elsewhere) passes its arguments in
  `<object>.rsp`, `archive.rsp` or `link.rsp` (`@file`, one quoted argument a line, quoted as the program reads it back:
  `\` escapes for GCC-like tools, the Microsoft C runtime's rules for the Microsoft ones).
- **macOS:** two sources with the same file name in one library are refused (the archive keeps one member per name).

Outputs are `<build>/<target dir>/<file>` (`libio.a`, `io.lib`, `vsebuild`, `io_tests_asan`, `libp.so`). Before running,
the build writes `<build>/flavor_targets.txt`: every program and test program in every flavor the tree builds, one
`<flavor>|<name>|<file>` line each, sorted. `--dry-run` prints the command lines instead of running them; `--plan-digest`
prints a 16-digit hash of every command, output and generated file of the plan (two tools that print the same digest plan
the same build). `--times` adds a line with the milliseconds each part took (`configure`, `scan`, `plan`, `state load`,
`commands`, `state write`: for a build that runs nothing, the whole cost; not printed with `--dry-run`, `--plan-digest` or a stopped build). The build ends with `vsebuild build: <n> ran, <n> up to date, <n> failed, <n> not run`.

## `compile_commands.json`

Every `vsebuild configure` and `vsebuild compdb` writes `<build>/compile_commands.json`: one entry per source of every
target the scan made (also those whose links cannot be built yet), plain flavor, with the options of the translation unit
that compiles it (its unity file's options when it is batched; `output` is that unity file's object), as an `arguments`
array, and the build tree as `directory`. `--link-root` (to either command) also writes a copy at the root, refreshed by
every later configure and `compdb` of that tree (the file layer makes no symbolic links).

`configure` and `compdb` also write the paths header the commands name (`<build>/generated/plain/build_paths.h`), so an editor or
clang-tidy reads the entries without a build. `scripts/tidy.sh` runs on this database: a tree configured with `--unity off`
(`VSEBUILD=<path>` names the tool, else the first `build/*/tools/vsebuild/vsebuild`).

## Installing the engine: `vsebuild install`

```
vsebuild install <prefix> [--config NAME | --build-dir DIR] [--root DIR]
```

Installs from a shared tree (`vsebuild configure <configuration> --shared`, then `vsebuild build engine`; a static tree is
refused: there is no single library to install). It writes, under the prefix and nowhere else:

| File | Content |
|---|---|
| `include/engine/*.h` | the public headers (`engine.h`, `engine_c.h`, `engine_loader.h`, `engine_abi_version.h`), no header of the engine's own |
| `lib/libengine.so.<major>` (macOS `lib/libengine.<major>.dylib`; Windows `bin/engine.dll`, `lib/engine.lib` and `bin/engine.pdb` when it exists) | the library, which carries its soname (macOS: install name `@rpath/libengine.<major>.dylib`); no development symbolic link is installed (the file layer makes none), the package files name the file itself |
| `lib/pkgconfig/engine.pc` | `Cflags: -I${includedir}` and `Libs: ${libdir}/libengine.so.<major> -Wl,-rpath,${libdir}` (Windows: `${libdir}/engine.lib`), version `<major>.<minor>.0` from `engine_abi_version.h` |
| `lib/cmake/Engine/EngineConfig.cmake`, `EngineConfigVersion.cmake` | plain text: `find_package(Engine)` gives the imported target `engine::engine` (its include path is the installed headers only); the version file accepts the same major version |
| `share/engine/manifest.txt` | every installed file but itself, one prefix-relative path per line, sorted |

Installing again over the same prefix replaces the files and gives the same manifest. The tests `engine_install_pkgconfig` (the
compiler and `engine.pc` alone) and `engine_install_consumer` (`find_package(Engine)`, skipped where `cmake` is not installed)
install to a scratch prefix and build and run `tests/engine_library/consumer` against it; a tree that is not shared prints
`SKIP:`.

## Cleaning: `vsebuild clean`

`vsebuild clean [--config C | --build-dir D] [--flavor plain|asan|tsan|all] [--dry-run] [--tests] [--all-files] [target...]`
removes what a build of the tree made, so that the next `build` runs the commands a fresh tree runs. It makes the plan a
`build` would make and deletes the files the plan's commands write: objects and unity files, archives, programs and libraries,
generated files, dependency files, the soname link beside a shared library, a macOS program's `.dSYM` and a Windows program's
`.pdb` and `.ilk`; the build state forgets those commands too. With no `--flavor` it cleans every flavor the tree builds;
with target names, those targets and what they link (as `build` would build them).

- **What stays:** the tree's choices (`vsebuild.conf`), what configure found (`.vsebuild/` but for the build state),
  `compile_commands.json`, the test logs (`Testing/`) and the tests' scratch files (`test-tmp/`). `--tests` removes the last two
  as well. `--all-files` removes everything in the tree but the choices and what configure kept (the old `rm -rf` and a
  configure in one); it takes no target and no `--flavor`.
- **What it never touches:** a path outside the build directory (a step that writes a committed file in the source tree), or
  behind a link that leads out of it; a link is removed as itself, never followed. A directory that has no `vsebuild.conf` is
  refused.
- `--dry-run` lists what would be removed and removes nothing. The last line says how many files and how many megabytes
  (`vsebuild clean: removed 30 files (5 MB)`, or `nothing to clean`). A file that cannot be removed is reported with its path and
  the exit status is 1; the others are still removed.
- The plan has to scan: a tree whose build files no longer scan is removed by hand.

## Editors: `vsebuild vscode`

```
vsebuild vscode [--config NAME | --build-dir DIR] [--root DIR]
```

Writes `.vscode/tasks.json` (build, test the current phase, test what changed; each runs this executable with the tree's
`--build-dir`) and `.vscode/launch.json` (one entry for every program and test program of the tree: `cppdbg` with gdb on Linux and
lldb on macOS, `cppvsdbg` on Windows). The entries sit between the two comment lines `// vsebuild:begin ...` and
`// vsebuild:end`, first in the `tasks` or `configurations` array; the next run replaces what is between them, and your own entries,
outside the lines, are kept (the files are read as JSON with comments). A file without the array, or with one marker line, is
refused and left alone. `.vscode/` is ignored by git. For clangd and the C/C++ extension, `vsebuild compdb --link-root` keeps
`compile_commands.json` at the root.

## Comparing with CMake: `vsebuild compare-cmake`

```
vsebuild compare-cmake <cmake build dir> [target...] [--config NAME | --build-dir DIR] [--root DIR]
                       [--flavor plain|asan|tsan|all]... [--cmake-target NAME]... [--differences FILE] [--partial]
```

While both build systems exist, this checks that the tool runs the commands the CMake build runs. It plans the targets in
the tree as `build` would (the same targets, flavors and tree options), reads the commands the CMake tree's Ninja would run
for `--cmake-target` (the same names when none is given; `ninja -t commands`, run with the make program the CMake tree's
cache names, so the CMake tree must be a Ninja tree), puts both sides into one form and compares them:

- **Paths** under either build tree are `${build}/...`, under the root `${source}/...`, with `.` and `..` folded; the compiler
  is its name without directory, version suffix or `.exe`. Command lines are split with a POSIX shell's quoting, or with
  the Windows command line's for an MSVC or clang-cl tree (there, a line run through `cmd /C "..."` is the commands inside
  the quotes, and CMake's `cmake -E vs_link_exe ... --` is the link after `--`). Response files are read in place; a unity file (the tool's or
  CMake's) is the sources it includes, each compared with that file's flags, so trees with unity builds on compare too.
- **A compile** is its source and flavor (from `-fsanitize=`), its defines and warnings as sets, its include directories and
  its other options in order. The object and dependency file names, `-c`, `-MD`, `-MMD` and `/showIncludes` are left out,
  and so is CMake's `CMAKE_INTDIR`. A command that only preprocesses (`-E`, `-S`, `/E`, `/P`) or compiles a file that is
  not a C, C++, Objective-C or assembly source (a precompiled header) is not compared. For `cl`, an option written with a
  dash is the same option with a slash (`-MDd` is `/MDd`), a repeated `/Zi`, `/FS` or `/external:W0` counts once, and
  `/external:I<dir>` is an include directory.
- **A link** is its output's file name (without `.exe`) and flavor (links of one name pair in order), the sources whose objects reach it (directly or through a library of either build),
  its system libraries in order (each once; a library named without a directory, `kernel32.lib`, is one) and its other options. `-o`, the group options, the linker's dependency file,
  `/pdb:` and `/implib:` are left out.

What is left is a difference, printed as `<kind>|<subject>`, with the flavors it was seen in:

| Kind | Subject | What differs |
|---|---|---|
| `only-cmake`, `only-vsebuild` | `<source>` or `<program>` | one side compiles the source or links the program |
| `flag-cmake`, `flag-vsebuild` | `<source> <flag>` | a define, warning, include directory or option of one side only |
| `order` | `<source> include_dirs`, `<source> options`, `<program> system_libs`, `<program> link_options` | the same items in another order |
| `object-cmake`, `object-vsebuild` | `<program> <source>` | an object only one side's link takes |
| `link-cmake`, `link-vsebuild` | `<program> <item>` | a system library or link option of one side only |

`tools/vsebuild/cmake_differences.txt` (or `--differences`) lists the intended ones, followed by the platform's own: `cmake_differences_windows.txt` on Windows (then `cmake_differences_windows_msvc.txt` or `cmake_differences_windows_clang_cl.txt` for the tree's compiler), `cmake_differences_posix.txt` on Linux and macOS and then `cmake_differences_linux.txt` or `cmake_differences_macos.txt` (and `cmake_differences_macos_arm64.txt`, `cmake_differences_macos_x86_64.txt`, and for an x86-64 tree on an Apple silicon Mac `cmake_differences_macos_rosetta.txt`); `cmake_differences_vulkan.txt` for a tree with the Vulkan backend, `cmake_differences_nojit.txt` for one without LuaJIT's JIT (`cmake_differences_shared.txt` adds those of the shared-library build, read together with them for that tree only), one `<kind>|<pattern>|<reason>` line
each, `#` comments; the pattern matches the subject with `*` (any run of characters) and `?`. A kind may name the flavor its difference comes from, `only-vsebuild[asan]|...`: in a comparison that compiles nothing in that flavor (the clang-cl tree builds plain only) the line is not judged stale. A line that matches no
difference is stale when the part of its pattern before the first blank matches a source or program that was compared (a
line about something outside the comparison is not judged; with `--partial`, for a comparison of some of the targets, no
line is judged stale). Every line that matches a difference counts as used, so a narrow line under a broad one is not
stale. The command prints each difference no line lists, each stale
line, and `compare-cmake: <n> compiles and <n> links compared; <n> listed differences, <n> not listed, <n> stale entries`;
it exits 0 when nothing is unlisted or stale, 1 otherwise, 2 when the tree, the differences file or the CMake tree's
commands cannot be read.

## Running tests: `vsebuild test`

```
vsebuild test [target...] [--config NAME | --build-dir DIR] [--root DIR] [--flavor plain|asan|tsan|all]...
              [-L REGEX | --label REGEX] [--label-exclude REGEX] [-R REGEX | --name REGEX] [--name-exclude REGEX] [--timeout SECONDS] [--jobs N] [--keep-going N] [--no-build] [--list] [--verbose]
```

builds the test executables named (`vsebuild build`'s rules; none named is every target of the flavors, which fails while a
target links one no build file makes yet), then lists the cases of each executable and runs them. Catch2 test executables are
the tests so far.

- **Discovery.** The built executable runs with `--list-tests --reporter xml` (the excluded tags as the test spec, from the build
  file's `test_exclude_tags` and the flavor's) in its own directory of the build tree; hidden cases (`[.]`) are not tests. The
  listing is kept in `<build>/.vsebuild/discovery/<executable>` and read again while the executable's size and modification
  time are the same, so an edit of `tests/phases.txt`, of a marker line or of a label key relabels the tests without a relink
  or a run of the program. An executable that is not built is reported and left out.
- **Names** are the case's name, then the target's `test_suffix` (`[portable]`, `[checks off]`, `[alloc count]`; words), then
  the flavor's (`[asan]`, `[tsan]`). Each test runs `<executable> "<case name>"` (the name escaped as a Catch2 test spec) in the
  executable's directory of the build tree.
- **Labels** of a test, sorted: `phase<N>` (the phase `tests/phases.txt` gives the case's source file: `<pattern>  <phase>` lines,
  `*` within one path segment, a trailing `/` for a subtree, `test:` and `testopt:` lines for tests that are not cases; a
  source with no phase, or two, is an error); in the plain flavor the target's `test_label` (default the directory's name under
  `tests/`; `none` for no label), in the others the flavor's name; the target's `test_labels`; and the labels of the case's
  markers. `-L` (or `--label`) keeps the tests with a label matching the regular expression, `--label-exclude` (ctest's `-LE`)
  drops those with one, `-R` (or `--name`) keeps the tests whose name matches and `--name-exclude` (ctest's `-E`) drops those whose name matches; the expressions are searched anywhere in the label or
  name, as ctest's are (`.`, `[a-z]`, `[^x]`, `*`, `+`, `?`,
  `|`, `( )`, `^`, `$`, `\`). `--timeout` caps the seconds any test may take (a test with a longer timeout of its own is
  killed at the cap and reported as a timeout).
- **Markers** apply to the case on the line below a group of `// vsebuild:` lines, or to every case of the file when the group is
  not above a `TEST_CASE`, `TEMPLATE_TEST_CASE` or `SCENARIO`: `soak`, `display`, `crash` and `docs` are labels;
  `timeout=<seconds>` kills the test (reported as a timeout); `env=NAME=value` adds an environment variable;
  `lock=<name>` keeps two tests with the same lock from running together; `serial` runs the test alone; `will_fail` passes it
  when it fails; `skip_return_code=<n>` (4 by default, as Catch2's skip) reports that exit code as a skip. A `[test.<name>]` section
  has no skip code unless it names one (the demos' `expect_run` skips with 77); its `env=NAME=value` items may name
  `${source}`, `${build}`, `${tree}`, `${dir}`, `${cc}` (the tree's C compiler, the file itself: on macOS `/usr/bin/clang` is a shim that adds the macOS SDK), `${cxx}` (its C++ compiler) and `${exe:<target>}` like its arguments.
  `stub_unbuilt=<reason>` lists the test as skipped with the reason when its program (or an executable its arguments name) is not built in the tree, as `stub=` does always (the shared library's tests in a static tree).
  A section may take `script = <file>` instead of `program`: bash runs the script of the build file's directory (or `${source}/...`) with the `arguments` after it (Linux and macOS; the checks of the bootstrap, the stripped copy of a test program).
  An argument that is exactly `${compile_flags:<program>}` becomes `--flag X` for each option, define and include directory of the compile of that program's first source, and `${link_args:<program>}` becomes `--link X` for each library and system item of its link line (the Linux libraries in one group): a test that compiles code against the libraries of a program, as `docgen samples` does against `docs_samples_link`.
  The output rules read what the test printed, with the regular expressions of `-L`: `skip_regex="<re>"` reports a skip when
  the output matches, `fail_regex="<re>"` fails the test when it matches (whatever the exit code), `pass_regex="<re>"` passes
  it only when it matches (the exit code does not count); they are checked in that order, and `will_fail` inverts the result.
  `soak_form` also registers the case, in the plain flavor only (`soak_form_all`: in every flavor), as `"<name> [soak]"`, run with `ENGINE_TEST_SOAK=1` and labelled with its phase and `soak`. `stub="<reason>"`
  lists the test and reports it as skipped with the reason, without running it.
- **Tests that are programs.** A `[test.<name>]` section of a build file declares a test that runs a built program target:
  `program` (a program target; a section naming anything else is a scan error), `arguments` (`${source}`, `${build}`, the build
  file's directory in the build tree, `${dir}`, its source directory, and `${cc}`, the tree's C compiler), `labels` (besides the `phase<N>` label from the
  `test:` line of `tests/phases.txt` and the directory's name) and `items` (the marker items above), `platforms`. An item is one word (a regular expression with a blank writes `.` for it). The test
  is named by the section, has no skip code, runs in the program's directory, and is listed by `--list` and selected by `-L` like
  a Catch2 case. A program that is not built is a note, not an error, unless the test is a `stub`.
- **Running.** `--jobs` tests at a time (the machine's processors by default), each its own process with its standard output and
  error in one file, killed with what it started at its timeout or on Ctrl-C. A test passes on exit code 0, is skipped on
  its skip code, and fails on any other exit or a signal. The run prints each failure as it happens (every test with
  `--verbose`), then the names of the failed tests with their whole output, the ten slowest tests and the counts; the output
  of every test is in `<build>/Testing/test-output.log`. `<build>/test-tmp/` (the pipeline cache and screenshot
  directories) is made before the run.
- **Which tests.** With no phase option `vsebuild test` takes the current phase (`CURRENT_PHASE`); a number takes that phase;
  `--affected` takes the current phase and the phases of the modules the changes since the base touched (the working tree and
  untracked files included), and the side phases of `SIDE_PHASES` that have tests in the run; `--all` takes every test.
  The base is, in order: `--since REF`; the commit `vsebuild test --start-day [REF]` recorded in the checkout's own git directory,
  if it is an ancestor of HEAD and not older than the last commit that changed `CURRENT_PHASE`; the merge-base with the upstream
  branch under the same rule; that last commit; HEAD. The first lines name the base and the rule. `tests/module_map.txt` gives
  each changed path its phases (the longest matching line; `-` for none); a changed path in no line is an error before anything
  is built. A change widens the run to every test when it touches `cmake/`, a `CMakeLists.txt` or `build.conf` (unless it
  only added lines; for the root `CMakeLists.txt` only `add_subdirectory` calls), `tests/phases.txt` or `tests/module_map.txt`
  (the same), `third_party/`, a header under `engine/foundation`, or the tool's rules, executor, scan, toolchains, probes and
  build-file reader; a `CMakeLists.txt` under `tests/`, `tools/` or `game/` never does. The window tests (`display`) are in a
  scoped run only for phase 1 or when `engine/foundation` or `tests/foundation` changed (`--display` and `--no-display` decide);
  the `crash` and `soak` tests run only with `--all`, `--crashes` and `--soak`. `--flavor plain|asan|tsan|all` chooses the flavors
  (default plain); `--dry-run` prints `would build: ...` and `would run X of Y tests (...)` and stops; `--no-build` skips the build.
  The last line is `ran X of Y tests (phases: ...; flavors: ...; display: ...; crash tests: ...; soak: ...) in N s`, where Y
  counts the tests of the executables that are built in the chosen flavors; a run that left tests out says so first, and the
  time of an `--all --flavor all` run that left nothing out is kept in `<build>/.last-full-run`. A test that ran over 30 s
  (60 s in a sanitizer flavor) without the `soak` label is named after the run. `--repo-root`, `--diff-from-file`,
  `--additive-from-file`, `--current-phase-file` and `--side-phases-file` replace git and the files for tests of the selection.
  `scripts/test-phase.sh --vsebuild ...` passes its arguments to `vsebuild test`.
- **`--list`** prints one line per test, its name and its labels (`;`-separated) after a tab, and runs nothing.
- Exit status: 0 every test passed or was skipped; 1 one failed or timed out; 130 stopped; 2 the tests could not be found.

## Tests

- `vsebuild_tests` (with `_asan` and `_tsan`): the executor and the build state (with the helper program `fake_compiler`,
  which writes its outputs from its inputs, writes a depfile or `/showIncludes` lines, sleeps or fails on request), the compiler discovery, the configurations, the probes, the `.pc` reader and
  the configure cache (on the recorded machines of `tests/vsebuild/fixtures/toolchain/`, read by `fake_host.h`), `os::Process` (with the helper program `process_child`), the
  dependency readers,
  the command layer, the rules (each family's command lines from fixture toolchains, unity batching, response files,
  `compile_commands.json` and the plan of a small tree), the comparison with CMake (reading Ninja's commands, the compared
  form, the differences and the differences file), the module map, the include scanner and the dependency check
  (on the gate's fixture trees), the build file, and the scan on `tests/vsebuild/fixtures/scan` for Linux and Windows (compared
  with `expected-linux.txt` and `expected-windows.txt`; on a difference the test writes `<name>.actual.txt` in its working
  directory).
- `compare_cmake_check` (Linux): configures a tree like the CMake tree the test runs in (its compiler family and unity mode)
  and compares the layers the tool builds so far, with their tests, in every flavor; skipped (77) in a tree it does not
  cover yet (not Ninja, or the shared-library build).
- `bootstrap_sources_check`: the bootstrap list is exact (Linux and macOS).
- `bootstrap_smoke`: `bootstrap.sh` builds the tool into a fresh directory and the tool runs (Linux and macOS).
- `self_host_check` (Linux): the bootstrapped tool configures a `linux` tree, builds the target `vsebuild` from the scan
  and its rules, the tool it built prints the same `--plan-digest`, and a second build runs nothing. The tree is
  configured with unity builds off: a unity object of the `debug` library carries the whole crash layer, whose vendored
  libraries are not built by the tool yet, while one object per source lets the static link take only what the tool
  uses.
