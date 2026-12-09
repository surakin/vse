# Phase 29 / Day 512 — Probes: System Libraries, SDKs and Feature Defines

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 511.

What `find_package` and `pkg_check_modules` find today, found by the tool itself.

## Tasks

- [x] `tools/vsebuild/probe/pc_file.*`: a reader for `.pc` files (variables, `${var}` expansion, `Cflags`, `Libs`, `Libs.private`, `Requires`, version comparisons), searching `PKG_CONFIG_PATH`, `PKG_CONFIG_LIBDIR` and the system's default directories (the list per distribution family written in the guide); no `pkg-config` program is run.
- [x] Probes for exactly the system libraries the CMake build links (the inventory's rows, no more: a library CMake finds only for its headers or loads at run time, such as the Vulkan loader or PipeWire, is not linked), with the 16 Windows system libraries and the macOS frameworks of the inventory; the Vulkan SDK from `VULKAN_SDK`/`ENGINE_VULKAN_SDK` (`--windows-vulkan=auto` drops Vulkan with a message when absent, as CMake does today), with the filtered copy of its headers (`vulkan/` and `vk_video/` only) into the Windows build tree; each falling back to a plain library search when no `.pc` exists, and each reported by `vsebuild configure` (inventory engine #61, #69, #70).
- [x] `slangc` (optional, with the pinned version of `BUILD.md`): found or reported absent; the shader re-mint step is offered only when found.
- [x] Feature defines from the probes: `ENGINE_RHI_HAVE_VULKAN`, `ENGINE_RHI_VULKAN_IN_BUILD`, `ENGINE_RHI_HAVE_DX12`, `ENGINE_RHI_HAVE_METAL`, `ENGINE_AUDIO_HAVE_PIPEWIRE`, `ASSET_MINT_HAVE_LUAJIT`, with the targets each applies to (as the inventory lists them).
- [x] The probe cache in the build tree (inputs: the configuration, the environment variables read, the `.pc` files' sizes and times); `vsebuild configure --fresh` drops it.
- [x] The map's `syslib` lines are read as probe names during coexistence (the CMake imported target names stay until Day 538, mapped by a table in the tool).
- [x] Comparison with CMake: on this machine, every library and define CMake found (`CMakeCache.txt` of the `linux` tree) is found the same; differences recorded.
- [x] Tests: `.pc` fixtures (nested `Requires`, variables, a missing dependency, a version too old), the cache's invalidation.
- [x] Program probes the tests need: `bash` (fatal without it, as today; on Windows Git's), `git`, `strip`, `nawk`/`original-awk` (optional), `llvm-readobj`/`readelf`/`dumpbin` where a test reads a binary (inventory tests D7).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [x] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 539.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild configure linux` reports the same system libraries, SDKs and feature defines as the CMake configure on this machine, from its own `.pc` reader.

## Notes

- **What was built:** `tools/vsebuild/probe/`: `pc_file.*` (the `.pc` reader and package resolution), `probes.*` (libraries,
  frameworks, programs, `slangc`, the feature defines), `cache.*` (the configure cache and `RecordingHost`, which records
  every question `configure` asks the machine), `syslib_names.*` (the `syslib` name table, read by the scan).
  `DiscoveryHost` gained `FileStamp` (a file's size and time, for the cache) and a `timeout_ms` on `Run`: `SystemHost` sends a
  timed program's output to a file in `.vsebuild/probes/` and polls `TryWait`, killing the program's group when the time is
  up (`slangc -v` gets 10 s, as CMake's `execute_process` gives it). `vsebuild configure` reads the cache, else runs discovery
  and the probes through a `RecordingHost` and writes the cache; `--fresh` ignores it.
- **Choices made:**
  - The cache keys on every answer, not only the listed inputs: the environment variables read, files and directories looked
    for, the content of each file read (a hash), each program's size and time, registry values, and the tool's own executable
    (a rebuilt tool with the same version string reused an old cache before that question was added: seen on this machine,
    an earlier build's `llvm-readobj` came back from the cache after the probe changed to `readelf`).
  - Link order follows pkg-config: each package before the ones it requires (reverse post-order of the requirement walk), a
    duplicate in its last place, so a static link resolves. Every version constraint is checked, also one on a package an
    earlier requirement read.
  - The binary reader is what the CMake tests use: `readelf` on Linux (found by `check_no_network.cmake` at test time),
    `link.exe` with MSVC, `llvm-readobj.exe` beside clang-cl.
  - The map's `syslib` names are translated in the scan (`Target::system_libs` holds probe names); an unknown name stays as
    written.
- **Comparison with CMake on this machine** (`build/linux/CMakeCache.txt` and `build/linux/build.ninja`), all the same:

  | What | CMake | `vsebuild configure linux` |
  |---|---|---|
  | wayland-client | 1.26.0; `/usr/lib/libwayland-client.so` `/usr/lib/libm.so`; `-I/usr/include` | the same |
  | xkbcommon, x11, xcursor, xi, xfixes | 1.13.2, 1.8.14, 1.2.3, 1.8.4, 6.0.2; `/usr/lib/lib{xkbcommon,X11,Xcursor,Xi,Xfixes}.so` | the same |
  | `CMAKE_DL_LIBS` | `-ldl` | `-ldl` |
  | PipeWire, SPA headers | `/usr/include/pipewire-0.3`, `/usr/include/spa-0.2` | the same |
  | `slangc`, `spirv-val` | `/usr/bin/slangc`, `/usr/bin/spirv-val` | the same (slangc 2026.18.2) |
  | bash, git, strip, nawk | `/usr/bin/bash`, `/usr/bin/git`, `/usr/bin/strip` (`ENGINE_STRIP_TOOL`), `/usr/bin/nawk` | the same |
  | readelf | found by `find_program(readelf)` in a test script | `/usr/bin/readelf` |
  | defines | `ENGINE_RHI_VULKAN_IN_BUILD=1`, `ENGINE_RHI_HAVE_VULKAN=1`, `ENGINE_AUDIO_HAVE_PIPEWIRE=1`, `ASSET_MINT_HAVE_LUAJIT=1`; no DX12, no Metal | the same |

  Differences: none in what is found. Where it is found differs only in time: CMake's readelf lookup runs inside a test.
  `configure` takes 0.4 s with probes, 4 ms from the cache.
- **Runs (2026-12-01, Linux):** plain `ran 295 of 12741 tests (phases: 3 12 29; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 22 s`,
  asan `ran 263 of 12745 tests (phases: 3 12 29; flavors: asan; ...) in 12 s`, tsan `ran 86 of 12749 tests (phases: 3 12 29; flavors: tsan; ...) in 4 s`,
  all passed; `ctest -L docs` 13 of 13. `vsebuild_tests` 86 cases pass under Clang (unity), GCC (`build/check-gcc`) and unity
  off (`build/check-nounity`); the bootstrap unity file compiles with Clang and GCC (`bootstrap_smoke`, `bootstrap_sources_check`
  pass). A hanging `slangc` (a script that sleeps) is refused after 10 s with nothing left running.
- **Not checked here:** the Windows libraries, the Vulkan header copy, Git's bash, `link.exe`/`llvm-readobj.exe` and the
  macOS frameworks run only against recorded machines until Days 533 and 534 (`KNOWN-ISSUES.md`).

- **Was Day 511 until 2026-11-30**, when `os::Process` moved before the configurations.
- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: **9 findings** (2 important, 7 nits), all fixed. Each fix with a test was shown to fail
without it (the fix reverted, the test run).

1. **Important: the cache missed what only a compiler run sees** (a sanitizer runtime installed after a flavor was dropped,
   `xcode-select -s`, a new Visual Studio). Fixed: a cache whose tree left a flavor out is never used, and the discovery asks
   what `xcrun` (`DEVELOPER_DIR`, `SDKROOT`, `/var/db/xcode_select_link`) and `vswhere` (the `_Instances` directory) answer
   from, so the cache records it. Tests: "a tree with a flavor left out is probed again", "what xcrun and vswhere answer from
   is among the questions". Left: a sanitizer runtime *removed* after a flavor probed fine is still not seen; the build of that
   flavor then fails, and `--fresh` probes again.
2. **Important: Windows could take System32's `bash.exe` (WSL).** Fixed: Git's install location before `PATH`, and a `bash`
   under the Windows directory refused. Test: "never System32's bash (WSL)".
3. Nit: an empty `PKG_CONFIG_LIBDIR` did not replace the system's directories. Fixed with `DiscoveryHost::HasEnvironment`
   (set, also to nothing). Test in "PKG_CONFIG_PATH first, PKG_CONFIG_LIBDIR replaces the system's".
4. Nit: a cache without its `choices` line was used for any choices. Fixed: the line is required. Test in "a changed answer,
   choice, version or a cut text asks again".
5. Nit: no line continuation in `.pc` files. Fixed: a line ending in `\` joins the next. Test: "a line ending in a backslash
   goes on on the next".
6. Nit: the Vulkan header copy kept headers the SDK dropped. Fixed: `DiscoveryHost::RemoveTree` empties it before the copy.
   Test in "the SDK's libraries, Git's bash and the filtered Vulkan headers".
7. Nit: `PcPackage::files` was documented for the cache and never read. Removed.
8. Nit: a failing `TryWait` in a timed run left the program running without its timeout. Fixed: it is killed and reaped. No
   test: the failure cannot be caused from a test.
9. Nit: STATUS.md and the day file were not in the diff yet (the review ran before them). Done in this commit.

Before the review, two bugs were found while writing the tests and fixed with tests: link items now come in pkg-config's
order (each package before the packages it requires, a static link resolves), and a version requirement on a package an
earlier requirement read is checked.
