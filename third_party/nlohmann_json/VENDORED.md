# Vendored nlohmann/json

Upstream: https://github.com/nlohmann/json
Pinned release: **v3.12.0** (tag `v3.12.0`)
License: `LICENSE.MIT` (MIT), unmodified.
`nlohmann/json.hpp`: the upstream `single_include/nlohmann/json.hpp`, unmodified
(sha256 `aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63`).

Per `PLAN.md` assumption #19 this is used by offline tools only (`tools/shader_cook`,
to read `slangc -reflection-json`), never linked into the engine, a game, the renderer
or an engine test target (the tool's own tests, `tests/shader_cook`, link it). Source vendor, not a submodule or `FetchContent`, so builds stay
offline and reproducible (same pattern as Catch2, assumption #16).

To update the pin: replace the two files from the new release tag and update the
version and checksum above.

## The build tool's build file (`build.conf`)

`build.conf` in this directory is what `vsebuild` builds the library from (it replaces `CMakeLists.txt` when CMake goes; both exist while they are compared with `vsebuild compare-cmake`). The library is header-only, so the file makes no target: tools that include it reach it through the module map's `include-dir` line. It carries the library's source list, definitions and options, each with the reason in its first comment. **When the library is updated** (a new upstream version, a file added or removed), change its source list in `build.conf` and in `CMakeLists.txt` together, and run `compare_cmake_check` (ctest, `vsebuild` label): it reports any difference between the two builds that `tools/vsebuild/cmake_differences.txt` does not list.
