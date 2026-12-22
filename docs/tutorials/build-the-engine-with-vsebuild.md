# Tutorial: Build and Extend the Engine with `vsebuild`

**Goal:** Go from a fresh clone to a running demo with `vsebuild`, then add a tool, a test with a long form, and a vendored C library, each in a few lines, and see what the tool decided at every step.

**You need:** a clone of the repository and the prerequisites of [BUILD.md](../../BUILD.md) for your system (a C++ compiler, and on Linux the system libraries it lists). No CMake, Ninja or other build tool. Background: [The build tool](../guide/build-tool.md).

## Steps

1. **Build the tool.** From the root of the clone, `./bootstrap.sh` (on Windows, `.\bootstrap.ps1` from a plain PowerShell) compiles one file with your compiler and writes `build/bootstrap/vsebuild`. It takes seconds. Every later command is `build/bootstrap/vsebuild <command>`; put its directory on `PATH` if you like.
2. **Choose a configuration.** `vsebuild configure linux` (or `windows-msvc`, `windows-clang-cl`, `macos-clang-arm64`, `macos-clang-x86_64`) finds the compilers, the sanitizers and the system libraries, and makes the tree `build/vse-linux/`. Options go on the same line: `--build-type release`, `--unity=off`, `--compiler=gcc`. A later `configure` keeps what you chose and changes only what you name.
3. **Build and run a demo.** `vsebuild build hello_window` builds that program and everything it links, in the plain flavor; run `build/vse-linux/demos/hello_window/hello_window`. The first build is the long one. Run the same command again: nothing runs, and the last line says `0 ran`. `vsebuild build` with no name builds every target of every flavor the tree has (plain, asan, tsan); `--flavor plain` keeps one.
4. **Run tests.** `vsebuild test` builds and runs the tests of the phase in progress. `vsebuild test --list` prints each test with its labels; `-R <regex>` picks by name and `-L <regex>` by label. `scripts/test-phase.sh --affected` runs what your changes can have touched, and `--all` runs everything.
5. **Add a tool without a build file.** Make `tools/hello_tool/main.cpp` with an `int main()` that calls `vse::out::PrintText("...")` (include `log/output.h`). Add one line to `tools/module_deps_check/modules.txt`, `module tools/hello_tool/ tools/hello_tool 14` (layer 14 is the programs of [ARCHITECTURE.md](../../ARCHITECTURE.md)), and one to `tests/module_map.txt`, `tools/hello_tool 6`, which says which phases' tests a change there selects. Then `vsebuild explain tools/hello_tool` says `program hello_tool` and why, and shows each library it links with the include behind it. `vsebuild build hello_tool` builds it. A new module of the engine is the same two map lines, a row in `ARCHITECTURE.md`, and its sources: a build file only if the scan is wrong.
6. **Add a test.** Make `tests/hello/hello_test.cpp` with Catch2 cases (`#include <catch2/catch_test_macros.hpp>`) and add `tests/hello/  6` to `tests/phases.txt`: every test file names the phase that owns it, and the build stops until it does. Above a long case write `// vsebuild: soak`; the case is a test labelled `soak` that a scoped run leaves out. `vsebuild build hello_tests` makes the executable; `vsebuild test hello_tests 6 --list` lists the quick case, and with `--all` the list also names the soak case (`--all --soak` runs it). Other markers (`timeout=`, `env=`, `lock=`, `display`, `crash`) are in the guide's section on tests.
7. **Add a vendored library.** Third-party code has no module, so the scan cannot make it: put the sources in `third_party/tinysum/` and a `build.conf` there, starting with a comment on why it exists:

   ```
   # tinysum: one static C library. Third-party code has no module line, so the scan cannot make it: this file does.
   name = tinysum
   sources = tinysum.c
   public_include_dirs = .
   flavors = plain
   ```

   Add `include-dir third_party/tinysum` to `tools/module_deps_check/modules.txt` so the include resolves. A header read by C++ needs `extern "C"` around its declarations. Then the program that uses it says so in its own `build.conf` (`links = tinysum`, with a comment on why the scan could not know), and `vsebuild explain tools/hello_tool` lists `link: tinysum  <- tools/hello_tool/build.conf: links`.
8. **Read what the tool decided when it surprises you.** `vsebuild explain <target | source | directory>` is the first command to try. After it, [the troubleshooting table](../guide/build-tool.md#troubleshooting) lists the messages you will meet.
9. **Another processor or system.** A configuration is a platform, a processor, a compiler and defaults, and the tool ships six. Configuring one for another operating system than the machine's is refused (build on that machine); on macOS `macos-clang-arm64` on an Intel Mac builds and links without running anything, and a new configuration is an entry in `tools/vsebuild/configurations.cpp`.

## Where to go next

- [The build tool](../guide/build-tool.md): every command, option, build file key and test marker.
- [Building and testing](../guide/building-and-testing.md): test phases, scoped runs and how to write a test.
- [BUILD.md](../../BUILD.md): what each platform needs installed.
