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

`bootstrap.cpp` is one translation unit that includes the tool's sources and exactly the engine sources the tool needs, file by
file; per-platform engine sources are in `tools/vsebuild/<platform>/bootstrap_<platform>.cpp`. The list is the one a static
linker would pull from the engine's libraries: `tests/vsebuild/bootstrap_sources.sh --print` computes it (compile every
foundation and job-system source, then follow strong symbol definitions from the tool's own objects), and
`bootstrap_sources.sh --check` (the test `bootstrap_sources_check`) fails, naming the file, when `bootstrap.cpp` misses a source
the tool needs or names one it does not. The crash-reporting layer (`foundation/debug`) is never part of the bootstrap: it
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

## Tests

- `vsebuild_tests` (with `_asan` and `_tsan`): the command layer.
- `bootstrap_sources_check`: the bootstrap list is exact (Linux and macOS).
- `bootstrap_smoke`: `bootstrap.sh` builds the tool into a fresh directory and the tool runs (Linux and macOS).
