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
| `explain` | what the scan decided about a target, a source or a directory, and why (below) |
| `configure`, `build`, `test`, `clean`, `install`, `compdb`, `compare-cmake` | not yet available |

Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, an unexpected argument); 69 the command
is not available in this version; `explain`'s own codes are below.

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
  `tests/support` is the library `test_support`; test targets include their own directory and `tests/support`; a test
  executable that runs death tests (it includes `debug/death_test.h` and calls `RunInChild`) gets
  `tests/debug/support/death_test_child.cpp`.
- **Links** follow the includes: every module a target's module includes, transitively, is linked through its library, and
  `explain` shows the include that caused each link. A module's `syslib` lines are its library's system libraries; a target that
  links `rhi` also links `rhi/backends`.
- **Flavors:** every flavor the platform has (Linux and macOS: plain, asan, tsan; Windows: plain, asan); vendored targets plain
  only.
- **Test markers:** `// vsebuild: <items>` lines in test sources (`soak`, `display`, `crash`, `docs`, `will_fail`, `serial`,
  `soak_form`, `timeout=`, `env=`, `skip_return_code=`, `lock=`, `pass_regex=`, `fail_regex=`, `skip_regex=`, `build_types=`) are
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
blank-separated items, continued in `sources_2`, `sources_3`, ... when it is long.

- **Top-level keys** describe the directory's target. Lists add (`defines`, `include_dirs`, `links`, ...), `sources` replaces
  the scanned files, `exclude` removes files, scalars replace. Paths and globs are relative to the build file's directory, or to
  the root with `${source}/`.
- In a directory with several targets, `sources`, `kind` and `name` are ambiguous (an error); the other keys apply to every
  target there.
- `[variant.<name>]` adds a target built from the same sources with its own keys; `[flavor.<plain|asan|tsan>]` holds `defines`
  and `test_exclude_tags` for one flavor; `[step.<name>]` and `[test.<name>]` declare host steps and non-Catch2 tests.
- Every key, its meaning and its section are in `docs/superpowers/specs/2026-11-29-build-tool-design.md` ("The build file in
  full"). A problem is reported as `<file>:<line>:<column>: <what>`.

The tree's first build file is `tools/vsebuild/build.conf`, which keeps the bootstrap files out of the tool's own sources.

## The compilers' dependency output

`tools/vsebuild/deps/` reads which headers a compile used: `ParseDepfile` reads the Make-syntax file Clang and GCC write with
`-MD -MF` (continuations, escaped blanks and `#`, `$$`, several targets, the empty rules of `-MP`, Windows drive letters), and
`ParseShowIncludes` takes MSVC's `/showIncludes` lines out of a compile's output, with a prefix that depends on the compiler's
language and is found once by `DetectShowIncludesPrefix` from a probe compile, as Ninja does.

## Tests

- `vsebuild_tests` (with `_asan` and `_tsan`): `os::Process` (with the helper program `process_child`), the dependency readers,
  the command layer, the module map, the include scanner and the dependency check
  (on the gate's fixture trees), the build file, and the scan on `tests/vsebuild/fixtures/scan` for Linux and Windows (compared
  with `expected-linux.txt` and `expected-windows.txt`; on a difference the test writes `<name>.actual.txt` in its working
  directory).
- `bootstrap_sources_check`: the bootstrap list is exact (Linux and macOS).
- `bootstrap_smoke`: `bootstrap.sh` builds the tool into a fresh directory and the tool runs (Linux and macOS).
