# Vendored Catch2

Upstream: https://github.com/catchorg/Catch2
Pinned release: **v3.15.3** (tag `v3.15.3`)
License: `LICENSE.txt` (Boost Software License 1.0), unmodified.

Per `PLAN.md` assumption #16, this is a source vendor (not a submodule,
not CMake `FetchContent`) so builds stay fully offline/reproducible.

## Pruned from the upstream release tarball

Only what's needed to build `Catch2`/`Catch2WithMain` as a CMake
subproject and use `catch_discover_tests` is kept:

- `CMakeLists.txt`, `LICENSE.txt` (root, unmodified)
- `src/` (full, unmodified — the library itself)
- `CMake/CatchConfigOptions.cmake`, `CMake/CatchMiscFunctions.cmake`
  (included by the root/`src` `CMakeLists.txt`)
- `extras/Catch.cmake`, `extras/CatchAddTests.cmake` (the
  `catch_discover_tests()` CMake integration)

Dropped: `docs/`, `tests/`, `examples/`, `benchmarks/`, `fuzzing/`,
`data/`, `tools/`, packaging files (`CMakePresets.json`, `meson.build`,
`BUILD.bazel`, `MODULE.bazel`, `conanfile.py`), CI config, and the
coverage-only `CMake/Find{codecov,Gcov,Lcov}.cmake` — none of these are
needed to consume Catch2 as a subproject the way this repo does. No
source file under the kept paths was modified.

`extras/Catch.cmake` and `extras/CatchAddTests.cmake` carry a small engine patch (marked `[engine patch]`; Phase 5
Day 86): `catch_discover_tests` takes `PHASE_MAP`/`PHASE_ROOT`, labels each test `phaseN` from its source file via
`cmake/EnginePhaseMap.cmake`, and `LABELS` and `ENVIRONMENT` (Phase 26 Day 316) accept several values (every element up to the next upper-case property
name). Re-apply it when updating the pin.

To update the pin: repeat this pruning against a newer release tarball
and update the version above.

## The build tool's build file (`build.conf`)

`build.conf` in this directory is what `vsebuild` builds the library from (it replaces `CMakeLists.txt` when CMake goes; both exist while they are compared with `vsebuild compare-cmake`). The one header CMake generates, `catch2/catch_user_config.hpp` (from `src/catch2/catch_user_config.hpp.in` with Catch2's default options), is committed as `engine_config/catch2/catch_user_config.hpp`: after an update, configure a CMake tree, copy `<build>/third_party/catch2/generated-includes/catch2/catch_user_config.hpp` over it, and check `git diff` shows only upstream's changes. It carries the library's source list, definitions and options, each with the reason in its first comment. **When the library is updated** (a new upstream version, a file added or removed), change its source list in `build.conf` and in `CMakeLists.txt` together, and run `compare_cmake_check` (ctest, `vsebuild` label): it reports any difference between the two builds that `tools/vsebuild/cmake_differences.txt` does not list.
