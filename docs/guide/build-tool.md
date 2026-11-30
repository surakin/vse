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
  warnings as errors.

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
| `configure`, `build`, `test`, `clean`, `install`, `compdb`, `explain`, `compare-cmake` | not yet available |

Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, an unexpected argument); 69 the command
is not available in this version.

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

## Tests

- `vsebuild_tests` (with `_asan` and `_tsan`): the command layer, the module map, the include scanner and the dependency check
  (on the gate's fixture trees).
- `bootstrap_sources_check`: the bootstrap list is exact (Linux and macOS).
- `bootstrap_smoke`: `bootstrap.sh` builds the tool into a fresh directory and the tool runs (Linux and macOS).
