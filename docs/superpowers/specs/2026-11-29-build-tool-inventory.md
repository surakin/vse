# Our own build tool: the CMake inventory

Written on Phase 29 Day 506 (2026-11-29, Linux, at commit `d52fa8c7`) for `docs/superpowers/specs/2026-11-29-build-tool-design.md`:
everything the CMake build does today, one row per item, each with the Phase 29 day that replaces it. Three passes read every
`CMakeLists.txt` and `.cmake` file of ours and of `third_party/` in full: (1) the root, `cmake/`, the presets and `engine/`; (2) the
test layer; (3) `tools/`, `game/`, `shaders/`, `third_party/` and the `.cmake` scripts run as tests or checks.

**Day numbers.** The passes were written against the day list before Day 506 split the test runner in two; in the rows below a day
of 520 or later is one less than its number now (old 520 is Day 521, ..., old 537 is Day 538), and "519" covers Days 519 and 520.
Rows marked **NONE**, **WRONG** or **PARTIAL** were resolved on Day 506: the section "Resolutions" at the end names the day file that
now owns each.


---

## CMake inventory: root CMakeLists.txt, cmake/, cmake/toolchains/, CMakePresets.json, engine/**/CMakeLists.txt

Read in full on 2026-11-29 (root 614 lines, cmake/ 9 files, toolchains 3 files, presets 71 lines, 24 engine CMakeLists.txt, 1766 lines).
"Day" is the Phase 29 day that replaces the row (plans/phase-29-build-tool.md). **NONE** = no day file names it.
**(!)** = a day names it but the day's text differs from what CMake does (see the note in the row).

### 1. Project, languages, standards, build types

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 1 | `cmake_minimum_required(3.21)`; 3.24 required for `ENGINE_BUILD_SHARED` (WHOLE_ARCHIVE genex) | CMakeLists.txt:1, :53-54, :62-63 | all | 536 (goes with CMake; nothing to replace) |
| 2 | `project(vse CXX C)`; C enabled for the generated Wayland protocol `.c` files and vendored C | CMakeLists.txt:40 | all | 509 (`.c` as C) |
| 3 | `enable_language(OBJCXX)` (`.mm`, ARC) and `enable_language(OBJC)` (`.m`: the Cocoa C host of tests/engine_library) | CMakeLists.txt:69-74 | macOS | 509/533 **(!)** Day 509 lists `.mm` and `.c` only; `.m` (Objective-C, ARC) has no scan rule |
| 4 | `CMAKE_CXX_STANDARD 20`, REQUIRED, EXTENSIONS OFF (`-std=c++20`, not gnu++20); same for OBJCXX | CMakeLists.txt:205-210 | all | 514 (implicit in the compile rule; not named) |
| 5 | Default `CMAKE_BUILD_TYPE Debug`; presets set Debug; CMake's implicit per-config flags (`-g` Debug on Clang/GCC; `/MDd /Zi /Ob0 /Od` on MSVC; `-O3 -DNDEBUG` / `/O2 /DNDEBUG` Release; RelWithDebInfo, MinSizeRel) | CMakeLists.txt:212-214; CMakePresets.json:10,18,27,36,44,52 | all | 514 **(!)** "the build types of the presets (debug by default)": no day gives an option for Release/RelWithDebInfo/MinSizeRel, nor names the MSVC runtime (`/MDd`) choice; several defines depend on the config (rows 9-10) |
| 6 | `CMAKE_EXPORT_COMPILE_COMMANDS ON` | CMakeLists.txt:204 | all (Ninja) | 514 |
| 7 | `ENGINE_PUBLIC_INCLUDE_DIR` = `include/` (C API headers; public include of `engine_c*` and `engine*`) | CMakeLists.txt:43; engine/engine_c/CMakeLists.txt:58,77,187,234 | all | 509 (map: `module include/engine/ engine_c`) |

### 2. Options and cache variables

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 8 | `ENGINE_BUILD_SHARED` (OFF): shared engine library; turns on PIC + hidden visibility globally | CMakeLists.txt:49-68 | Linux, macOS, Windows | 510 (`--shared`), 524 |
| 9 | `ENGINE_CRASH_HANDLER_DEFAULT=0` for Release/MinSizeRel, `=1` otherwise (global define) | CMakeLists.txt:200 | all | **NONE** (not in 521's named features nor 514) |
| 10 | `ENGINE_BUILD_CONFIG="<lower-case config>"` (global define) | CMakeLists.txt:201 | all | **NONE** |
| 11 | `ENGINE_COMPILE_ONLY` (OFF; forced ON for arm64 on a non-arm64 host): no `enable_testing`, no Catch2 discovery, no soak registration, no shader minting | CMakeLists.txt:78, :97-102, :239-245; cmake/EngineTestPhases.cmake:17-19,68-70 | macOS (any) | 510, 533 |
| 12 | `ENGINE_SPLIT_DEBUG_INFO` (OFF): `-g` everywhere + POST_BUILD `scripts/split-debug.sh <exe>` on programs calling `engine_split_debug_info` (stripped program + `.debug`, build id kept) | CMakeLists.txt:154-157, :189-196 | Linux | 510/514 **(!)** Day 514 says `--split-debug-info` = `-gsplit-dwarf`; CMake does `-g` + objcopy/strip via split-debug.sh (symbol-store workflow), not split DWARF |
| 13 | `ENGINE_DSYM` (ON) + `xcrun --find dsymutil`; `engine_dsym(<t>)` POST_BUILD: rm old `.dSYM`, run dsymutil only for Debug/RelWithDebInfo, else just remove stale bundle | CMakeLists.txt:162-186 | macOS | 510 (`--dsym`), 533 |
| 14 | `ENGINE_FORCE_DEBUG_CHECKS` -> `ENGINE_DEBUG_CHECKS=1` | CMakeLists.txt:230,232-234 | all | 510, 521 |
| 15 | `ENGINE_FORCE_SLOW_CHECKS` -> `ENGINE_SLOW_CHECKS=1` | CMakeLists.txt:231,235-237 | all | 510, 521 |
| 16 | `ENGINE_UNITY_BUILD` (ON) -> `CMAKE_UNITY_BUILD`, `CMAKE_UNITY_BUILD_BATCH_SIZE 16`; set after third_party so vendored code is not unity-built (Windows: after sentry; macOS: after libbacktrace/sentry) | CMakeLists.txt:297-299, :400-402, :515-517 | all | 514 |
| 17 | `ENGINE_WINDOWS_VULKAN` AUTO/ON/OFF (STRINGS property); ON without SDK is fatal; bad value fatal | CMakeLists.txt:119-141 | Windows | 510 (`--windows-vulkan`), 511 |
| 18 | `ENGINE_HAVE_VULKAN` (derived: Linux ON, macOS OFF, Windows per SDK/option) | CMakeLists.txt:116-144 | all | 511 |
| 19 | `ENGINE_PLATFORM` / `ENGINE_ARCH` from system name + `CMAKE_OSX_ARCHITECTURES`/processor; fatal for unsupported (Android/iOS, other macOS archs, others) | CMakeLists.txt:81-110 | all | 510 |
| 20 | `CMAKE_OSX_DEPLOYMENT_TARGET 13.3` (cache, only when not cross) + presets' `CMAKE_OSX_ARCHITECTURES` x86_64/arm64 | CMakeLists.txt:36-38; CMakePresets.json:44,52 | macOS | 510 |
| 21 | `ENGINE_C_TEST_EXTENSION` (ON): compiles `test_state.cpp`, `ENGINE_TEST_EXTENSION=0/1` | engine/engine_c/CMakeLists.txt:11-16,47-49 | all | 521 |
| 22 | `ENGINE_LIBRARY_WITH_IMPORTER` (ON): `ENGINE_C_WITH_IMPORTER=0/1`, links `asset_import`, adds it to the shared library, makes `engine_c_noimport` | engine/engine_c/CMakeLists.txt:20-25,69-71,75-87,102-104 | all | 521 |
| 23 | `ENGINE_LUAJIT_JIT` OFF in preset `linux-nojit` (option itself lives in third_party/luajit) | CMakePresets.json:18 | Linux | 518 (`--jit`) |
| 24 | `ENGINE_TEST_TMP_DIR` = `<build>/test-tmp`; `file(MAKE_DIRECTORY test-tmp/pipeline-cache test-tmp/screenshots)` at configure; consumers pass `ENGINE_TEST_CRASH_DIR=test-tmp/crash-dumps/<target>` etc. | CMakeLists.txt:248-249 | all | 521 (paths) **(!)** the directory creation at configure has no task; nothing says vsebuild makes `test-tmp/pipeline-cache` and `screenshots` |
| 25 | Toolchain overrides `ENGINE_VS_INSTALL_DIR`, `ENGINE_WINDOWS_SDK_DIR`, `ENGINE_WINDOWS_SDK_VERSION`, `ENGINE_LLVM_DIR` (cache var or env), passed to try_compile | cmake/toolchains/windows-common.cmake:7-35; windows-clang-cl.cmake:9 | Windows | 510 **(!)** Day 510 does not name the four overrides |
| 26 | `ENGINE_VULKAN_SDK` / `VULKAN_SDK` env / newest `C:/VulkanSDK/<v>` with `Include/vulkan/vulkan_core.h` | cmake/toolchains/windows-common.cmake:178-197 | Windows | 511 **(!)** Day 511 names only `VULKAN_SDK`; `ENGINE_VULKAN_SDK` and the `C:/VulkanSDK` newest-version search are missing |
| 27 | Sentry cache options forced: `SENTRY_BACKEND=breakpad`, `SENTRY_TRANSPORT=none`, `SENTRY_BUILD_SHARED_LIBS/TESTS/EXAMPLES/BENCHMARKS OFF`, `SENTRY_ENABLE_INSTALL OFF`; `CMAKE_C_STANDARD 11` for sentry when `C11` (Linux, macOS; not Windows) | cmake/EngineSentry.cmake:7-20; CMakeLists.txt:399,508 | all | 517 |
| 28 | `SENTRY_THREAD_STACK_GUARANTEE_AUTO_INIT OFF` | CMakeLists.txt:275 | Windows | 517 (implicit in "defines of today"; not named) |

### 3. Compiler and toolchain discovery

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 29 | Linux: `find_program(clang++ clang)` before `project()` unless a compiler/toolchain/`CC`/`CXX` is given; else CMake default (GCC) | CMakeLists.txt:10-18 | Linux | 510 |
| 30 | macOS: `xcrun --find clang++/clang` (never PATH clang); fatal with `xcode-select --install` hint | CMakeLists.txt:24-35 | macOS | 510 |
| 31 | vswhere `-latest -products * -requires ...VC.Tools.x86.x64 -property installationPath -utf8`; `Microsoft.VCToolsVersion.default.txt`; `bin/Hostx64/x64/{cl,link,lib}.exe` checked | windows-common.cmake:37-75 | Windows | 510, 532 |
| 32 | Windows SDK: registry `KitsRoot10`, newest `10.*` with `um/windows.h` + `um/x64/kernel32.lib`; `rc.exe`, `mt.exe` checked | windows-common.cmake:77-106 | Windows | 510 (resource compiler in `Toolchain`) **(!)** `mt.exe` (needed for the manifest, row 47) not named |
| 33 | Developer-prompt guard: fatal if `VCToolsInstallDir`/`WindowsSdkDir`/`WindowsSDKVersion` name another toolset; warning when an override was given | windows-common.cmake:108-139 | Windows | **NONE** (510 says "without a developer prompt" but not this mix check) |
| 34 | Include/lib dirs passed as flags, not env: `/external:I` (cl) or `/imsvc` (clang-cl) for MSVC+SDK include dirs, `/external:W0` (cl), `/LIBPATH:` on exe/shared/module links, `/I` for rc | windows-common.cmake:141-176; windows-msvc.cmake:9-11; windows-clang-cl.cmake:40 | Windows | 510 **(!)** Day 510 says "the INCLUDE/LIB/PATH a compile needs" and Day 507 captures `vcvars64.bat`'s environment; CMake deliberately passes them as system-include flags (warnings off in SDK headers under /W4 /WX) and never depends on the environment |
| 35 | clang-cl: LLVM from VS `VC/Tools/Llvm/x64`, registry `HKLM\SOFTWARE\LLVM\LLVM`, `%ProgramFiles%/LLVM`; `clang-cl.exe`, `lld-link.exe`, `llvm-lib.exe` | windows-clang-cl.cmake:9-39 | Windows | 510 |
| 36 | clang-cl: newest `lib/clang/<v>/lib/windows/clang_rt.builtins-x86_64.lib` (natural sort), fatal if absent; `link_libraries()` into every program (`__udivti3`) | windows-clang-cl.cmake:42-55; cmake/EngineCompilerOptions.cmake:148-150 | Windows | **NONE** |
| 37 | `CMAKE_SYSTEM_NAME Windows`, `CMAKE_SYSTEM_PROCESSOR AMD64`; fatal if host is not Windows | windows-common.cmake:15-20 | Windows | 510 |
| 38 | `ENGINE_WINDOWS_RUNTIME_DIRS` (cl.exe's bin, for the ASan DLL on test PATH) | windows-common.cmake:199-200 | Windows | 519 (implied by the runner) **(!)** not named |
| 39 | `ENGINE_MSVC_LIKE`, `ENGINE_CLANG_CL` detection | EngineCompilerOptions.cmake:21-24,75-78 | Windows | 510 |

### 4. Compile options, definitions, link options

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 40 | `ENGINE_PRODUCTION_COMPILE_OPTIONS` Clang/GCC: `-fno-exceptions -fno-rtti -fno-stack-protector`; Apple adds `-fasynchronous-unwind-tables`; applied PRIVATE per engine library, CXX/OBJCXX only (not C) | EngineCompilerOptions.cmake:43-49; every engine CMakeLists (`target_compile_options ... PRIVATE`) | Linux, macOS | 509 (zones), 514 |
| 41 | `ENGINE_PRODUCTION_COMPILE_OPTIONS` MSVC: `/EHs-c- /GR- /GS- /D_HAS_EXCEPTIONS=0` | EngineCompilerOptions.cmake:146 | Windows | 509, 514, 532 |
| 42 | `ENGINE_WARNING_COMPILE_OPTIONS`: `-Wall -Wextra -Werror` (C/CXX/OBJC/OBJCXX); `/W4 /WX /wd4324` (C/CXX); added globally after third_party | EngineCompilerOptions.cmake:58-59,145; CMakeLists.txt:285,403,520 | all | 509, 514 |
| 43 | `ENGINE_FP_COMPILE_OPTIONS`: `-ffp-contract=off -fno-fast-math` (Clang/GCC); `/fp:precise` (cl); `/clang:-ffp-contract=off /clang:-fno-fast-math` (clang-cl); global after third_party | EngineCompilerOptions.cmake:52,95-99; CMakeLists.txt:285,403,520 | all | 509, 514 |
| 44 | `ENGINE_EXCEPTIONS_COMPILE_OPTIONS` (`/EHsc` on MSVC, empty elsewhere) PUBLIC on `Catch2` (reaches every test) | EngineCompilerOptions.cmake:53,92; CMakeLists.txt:264-266 | all | 509 (tests zone), 516 |
| 45 | Strip `/EHsc`, `/GR`, `/RTC1` from CMake's default MSVC flags (`CMAKE_CXX_FLAGS`, `_DEBUG`, `CMAKE_C_FLAGS_DEBUG`) | EngineCompilerOptions.cmake:101-110 | Windows | 514/532 (implicit: the tool never adds them) **(!)** worth one comparison line: /RTC1 must stay off (ASan) |
| 46 | `ENGINE_WINDOWS_COMPILE_OPTIONS` `/utf-8` (C/CXX), `/permissive- /Zc:__cplusplus /Zc:preprocessor` (cl CXX only); `ENGINE_WINDOWS_DEFINITIONS` `NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS` (global after third_party) | EngineCompilerOptions.cmake:86-91; CMakeLists.txt:285-286 | Windows | 509, 514, 532 |
| 47 | `/Zi /FS` on every C/CXX compile; `/DEBUG:FULL` on every link (PDB + RSDS build id) | EngineCompilerOptions.cmake:114-115 | Windows | 532 ("PDBs") |
| 48 | `cmake/engine.manifest` added as a source to every executable (deferred walk of all directories), merged by `mt.exe` (UTF-8 code page, long paths, PerMonitorV2, Win10/11 GUID) | EngineCompilerOptions.cmake:124-141; cmake/engine.manifest | Windows | **NONE** **(!)** Day 536 even deletes `engine.manifest` "if only CMake reads it"; no day embeds it under vsebuild |
| 49 | Subsystem: CMake passes `/subsystem:console` to every exe; `ENGINE_WINDOWED_PROGRAM`'s `#pragma comment(linker,"/SUBSYSTEM:WINDOWS")` overrides; clearing it breaks Catch2-main tests (LNK1561) | EngineCompilerOptions.cmake:117-122 | Windows | 525/532 **(!)** Day 525 sets the GUI subsystem "from the entry point the scan found"; CMake's design is: always pass console, let the source pragma win. Choosing per target duplicates the pragma; dropping the console flag reintroduces LNK1561 |
| 50 | `ENGINE_MACOS_COMPILE_OPTIONS` `-fobjc-arc` (OBJC/OBJCXX); `ENGINE_MACOS_DEFINITIONS __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES=0` (global after third_party) | EngineCompilerOptions.cmake:63-64; CMakeLists.txt:403-404 | macOS | 509, 533 |
| 51 | `-Wl,--build-id` on every link | CMakeLists.txt:147-149 | Linux | **NONE** |
| 52 | sentry under clang-cl: `-Wno-error -w` PRIVATE (vendored only) | CMakeLists.txt:281-283 | Windows (clang-cl) | 517/532 (not named) |
| 53 | macOS foundation libs: fatal if two sources of one library share a base name (archive/dsymutil keep one) | engine/foundation/CMakeLists.txt:206-218 | macOS | **NONE** |

### 5. Sanitizer flavors

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 54 | Clang/GCC: ASan flavor `-fsanitize=address,undefined -fno-sanitize=vptr -fno-omit-frame-pointer -g` / link `-fsanitize=address,undefined`; TSan `-fsanitize=thread -fno-omit-frame-pointer -g` / link `-fsanitize=thread`; `ENGINE_HAVE_ASAN/TSAN` TRUE | EngineCompilerOptions.cmake:65-70 | Linux, macOS | 510 (probes), 514 |
| 55 | MSVC ASan: `/fsanitize=address /D_DISABLE_STL_ANNOTATION`, no link option; no TSan; clang-cl: `ENGINE_HAVE_ASAN FALSE` (runtime libs not wired) | EngineCompilerOptions.cmake:148-162 | Windows | 510, 514, 532 **(!)** Day 510's "compile and link a one-line program" probe may enable asan on clang-cl, which CMake disables by rule (the preset is plain only) |
| 56 | Sanitizer flags PUBLIC on `foundation_base_asan/_tsan` only; reach every flavored library by linking | engine/foundation/CMakeLists.txt:301-310 | all | 514 |
| 57 | `engine_asan_runtime(<t>)`: POST_BUILD copy `clang_rt.asan_dynamic-x86_64.dll` and `clang_rt.asan_dbg_dynamic-x86_64.dll` beside each ASan exe/dll | EngineCompilerOptions.cmake:26-36; engine/engine_c/CMakeLists.txt:209 | Windows (cl) | **NONE** |
| 58 | Flavor naming: every module library `X`, `X_asan`, `X_tsan`; Linux/macOS 3, Windows plain+asan; a few modules use per-platform `foreach` loops (jobs, text, ecs, spatial, database, storage, physics, audio, audio_physics, net, ui, ui_window, asset, asset_import, animation, script*, engine_c), others a function + `ENGINE_HAVE_*` (platform, rhi, renderer, scene) | all engine/*/CMakeLists.txt | all | 514 |
| 59 | Aggregate targets `engine_tests_plain/asan/tsan` (by target-name word `asan`/`tsan`, third_party and EXCLUDE_FROM_ALL skipped), `engine_flavor_needs(<flavor> <t>...)` (plain helpers an asan/tsan test runs), `ENGINE_FLAVOR_EXTRA_FILES`, file `<build>/engine_flavor_targets.txt` read by `test_phase_script_flavor_targets` | cmake/EngineFlavorTargets.cmake:1-106 | all | 520 **(!)** no day names per-flavor build targets, the cross-flavor "needs" or the flavor_targets file the ctest reads (529's "remaining tests" ports only the check) |
| 60 | Vendored libraries linked into flavors: `backtrace`, `sentry`, `freetype`, `sqlite3`, `luajit` one plain build for all flavors; `vorbis${suffix}`, `png${suffix}`, `yyjson${suffix}`, `stb_jpeg${suffix}` per flavor | foundation:236,266,284; text:22,30,35,40; database:32,45; script:54; audio:51,71; asset_import:37,47 | all | 516/517/518 **(!)** the spec's "every library in every flavor" differs; no day records which vendored libraries stay plain-only |

### 6. System libraries, probes and feature defines

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 61 | `find_package(PkgConfig REQUIRED)`; `pkg_check_modules(... REQUIRED IMPORTED_TARGET)` for `wayland-client`, `xkbcommon`, `x11`, `xcursor`, `xi`, `xfixes` -> `PkgConfig::*`, PUBLIC on `platform*` | engine/platform/CMakeLists.txt:41-54,90 | Linux | 511 **(!)** Day 511's list adds `wayland-cursor`, `xcb`, `alsa`, `vulkan`, `libpipewire-0.3` (linking), `pthread` that CMake does not link (Vulkan, PipeWire are dlopen'd/headers only), and the module map has `syslib` lines for only 3 of the 6 |
| 62 | `CMAKE_DL_LIBS` PUBLIC on `foundation_base*` (Linux, macOS) and `audio*` (if non-empty) | foundation:228,279; audio:67-69 | Linux, macOS | 511 (`dl`) |
| 63 | `find_path(ENGINE_PIPEWIRE_INCLUDE pipewire/pipewire.h PATH_SUFFIXES pipewire-0.3)`, `find_path(ENGINE_SPA_INCLUDE spa/param/audio/format-utils.h PATH_SUFFIXES spa-0.2)`; SYSTEM PRIVATE includes on `audio*` | engine/audio/CMakeLists.txt:33-34,61-62 | Linux | 511 **(!)** headers only (no link); SPA not named |
| 64 | `ENGINE_AUDIO_HAVE_PIPEWIRE=1/0` PRIVATE on `audio*` | engine/audio/CMakeLists.txt:63,65 | Linux | 511 |
| 65 | `ENGINE_RHI_VULKAN_IN_BUILD=1/0` PRIVATE on `rhi*` | engine/rhi/CMakeLists.txt:101-105 | all | 511 |
| 66 | `ENGINE_RHI_HAVE_VULKAN=1` PUBLIC on `rhi_vulkan*` (reaches tests via `rhi_backends`) | engine/rhi/CMakeLists.txt:116 | Linux, Windows+SDK | 511 |
| 67 | `ENGINE_RHI_HAVE_DX12=1` PRIVATE on `rhi_backends*` | engine/rhi/CMakeLists.txt:144 | Windows | 511 |
| 68 | `ENGINE_RHI_HAVE_METAL=1` PRIVATE on `rhi_backends*` | engine/rhi/CMakeLists.txt:148 | macOS | 511 |
| 69 | Vulkan headers on Windows: `file(COPY <SDK>/Include/vulkan <SDK>/Include/vk_video ... FILES_MATCHING *.h)` into `<build>/vulkan_headers` (so slang/shaderc/dxc headers are not exposed); SYSTEM PUBLIC include on `foundation_base*` | CMakeLists.txt:291-295; engine/foundation/CMakeLists.txt:255-257 | Windows | **NONE** (511 finds the SDK but not the filtered copy) |
| 70 | Windows system libs: `wtsapi32 user32 bcrypt` (foundation_base), `advapi32 bcrypt shell32 ole32` (foundation_io), `dbghelp psapi synchronization` PRIVATE (foundation_debug), `advapi32` (foundation_settings), `user32 shell32 gdi32 ole32` (platform), `d3d12 dxgi dxguid` (rhi_dx12), `ole32 avrt` PRIVATE (audio), `ws2_32 iphlpapi` (net) | foundation:259,262,266,269; platform:66; rhi:124; audio:53; net:75 | Windows | 511/532 **(!)** Day 511 names only "the D3D12/DXGI system libraries"; the other 13 have no map `syslib` line or probe |
| 71 | macOS frameworks: CoreGraphics+Foundation (foundation_base), Foundation+CoreServices (io), CoreFoundation (settings), AppKit+QuartzCore (platform), Metal+QuartzCore+Foundation+AppKit (rhi_metal), AudioToolbox+CoreAudio+CoreFoundation (audio), AppKit+QuartzCore (engine_c*, engine*) | foundation:279,282,287; platform:79; rhi:132; audio:74; engine_c:67,85,199 | macOS | 511, 533 |
| 72 | `ENGINE_HAVE_VULKAN` on Linux assumes `<vulkan/vulkan_core.h>` in `/usr/include` (no find) | engine/foundation/CMakeLists.txt:247-248 | Linux | 511 |

### 7. Vendored libraries (add_subdirectory from the root; their own CMake is out of this scope)

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 73 | `third_party/catch2` | CMakeLists.txt:250 | all | 516 |
| 74 | `freetype`, `sqlite`, `zlib`, `libpng`, `libogg`, `libvorbis`, `stb_image`, `yyjson` (in that order, before engine options) | CMakeLists.txt:252-262 | all | 516 |
| 75 | `luajit` only when Linux/Windows/Darwin | CMakeLists.txt:258-260 | all three | 518 |
| 76 | `libbacktrace` (Linux, macOS; not Windows: DbgHelp) | CMakeLists.txt:396,502 | Linux, macOS | 517 |
| 77 | `sentry_native` via `engine_add_sentry([C11])`, binary dir `<build>/third_party/sentry_native` | cmake/EngineSentry.cmake:7-20; CMakeLists.txt:276-277,398-399,507-508 | all | 517 |

### 8. Directory/target sets per platform (root)

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 78 | Linux builds every directory (engine, tools, tests, game, shaders, the 26 gates) | CMakeLists.txt:502-614 | Linux | 509, 522-527 |
| 79 | Windows list: no libbacktrace, no `tests/docgen`, no `tools/metal_mint`, no `tests/macos`; adds `tests/windows`; `EngineDeathTests` included mid-list | CMakeLists.txt:270-389 | Windows | 509/532 **(!)** a directory left out per platform (tests/docgen on Windows) needs a build-file key; Day 506's key list has `flavors` but no platform-selection key |
| 80 | macOS list: adds `tools/metal_mint` (before shaders), `tests/macos`; no Vulkan/DX12 | CMakeLists.txt:393-500 | macOS | 509, 533 |
| 81 | Status messages (compile-only, Vulkan on/off, per-platform summary, shared module count) | CMakeLists.txt:66,101,138-140,242,385,498; engine_c:221 | all | 510 (`vsebuild configure` prints) |

### 9. Engine module libraries (one row per pattern; sources, includes, links)

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 82 | Foundation: 4 static layers `foundation_base` (base+os+mem+log+cstr+math+string incl. committed `string/generated/*` Unicode tables), `foundation_io`, `foundation_debug` (PRIVATE backtrace+sentry), `foundation_settings`, + INTERFACE aggregate `foundation`; PUBLIC include `engine/foundation` | engine/foundation/CMakeLists.txt:119-243 | all | 515 (map modules; listed difference), 517 (debug) |
| 83 | Foundation platform sources (os/posix, os/linux, os/windows, os/macos incl. `session.mm`; io/posix, io/linux, io/windows, io/macos incl. `special_folders.mm`, `fsevents_watcher.cpp`; settings/<os>; debug backends) | engine/foundation/CMakeLists.txt:4-117 | all | 509 (platform-dir lines) |
| 84 | Conditional sources NOT in a platform directory: `os/gpu_driver_probe.cpp` (Linux; Windows only with Vulkan; never macOS), `debug/stack_trace_backtrace.cpp` (Linux+macOS, not Windows), `rhi/vulkan/vk_xlib_surface.cpp` (Linux only), `rhi/vulkan/*` only with `ENGINE_HAVE_VULKAN` | foundation:9,48-50,16,100; rhi:49-53,109 | all | **NONE** (509's scan only drops other platforms' directories; these need a rule or build file) |
| 85 | `platform` static + `platform_input` INTERFACE (headers only, so `ui`/`script_media` do not link Wayland/X11); includes rooted at `engine/`; committed Wayland protocol `.c` files | engine/platform/CMakeLists.txt:5-6,8-36,86-99 | all | 522 **(!)** with one library per map module (`engine/platform/` is one module) and links from include edges, `ui`'s include of `platform/input.h` makes every ui consumer link `platform` and the six display libraries; no day keeps the header-only split |
| 86 | `jobs`: sources + per-OS `thread_platform.cpp`; links `foundation` | engine/jobs/CMakeLists.txt:1-59 | all | 522 |
| 87 | RHI: `rhi` (core + null), `rhi_vulkan`, `rhi_dx12` (+PRIVATE include `shaders/` for `mipgen.comp.dxil.inc`), `rhi_metal` (`.mm`, +PRIVATE `shaders/` for `.metallib.inc`), `rhi_backends` (`backends/backends.cpp`, links all present backends); renderer never links backends | engine/rhi/CMakeLists.txt:9-158 | all | 509 (backend rule), 522, 532, 533 |
| 88 | Renderer split into `renderer_reflection` (shader_mint links it), `renderer`, `renderer_passes` (embed `*.spv.inc`, PRIVATE include `shaders/`) to keep `shader_mint -> renderer -> generated .inc` acyclic | engine/renderer/CMakeLists.txt:1-79 | all | 522/525 **(!)** `engine/renderer/` is one map module = one vsebuild library, so with `slangc` present the re-mint step (525) makes a cycle `shader_mint -> renderer -> *.spv.inc -> shader_mint`; no day addresses it |
| 89 | `text` (PRIVATE freetype; Windows links only `foundation_io`) | engine/text/CMakeLists.txt:1-40 | all | 522 |
| 90 | `ui` (links `text`, `platform_input`; Windows also `foundation_settings`), `ui_window` (ui + platform) | engine/ui/CMakeLists.txt; engine/ui_window/CMakeLists.txt | all | 522 |
| 91 | `ecs`, `spatial`, `storage`, `physics`, `audio_physics`, `scene`, `animation`, `asset`, `net` libraries (sources lists, links per CMake; Windows variants link individual foundation layers) | engine/{ecs,spatial,storage,physics,audio_physics,scene,animation,asset,net}/CMakeLists.txt | all | 523 |
| 92 | `database` + `database_sqlite` (PRIVATE sqlite3) as two libraries | engine/database/CMakeLists.txt:1-46 | all | 523 (one map module; listed difference expected) |
| 93 | `net`: POSIX sources on Linux/macOS (+`linux_hooks`/`poller_epoll` or `macos_hooks`/`poller_kqueue`), Windows sources (`windows/`) | engine/net/CMakeLists.txt:21-62 | all | 509, 523 |
| 94 | `audio`: per-OS device (`linux/` ALSA+PipeWire, `windows/wasapi`, `macos/coreaudio`); PRIVATE `vorbis${suffix}` | engine/audio/CMakeLists.txt:1-76 | all | 523 |
| 95 | `asset_import`: includes C file `png_guard.c` (production options CXX/OBJCXX only, so C keeps exceptions-free default); PRIVATE `yyjson png stb_jpeg` per flavor | engine/asset_import/CMakeLists.txt:18,37,47 | all | 523 |
| 96 | `script`: `luajit/luajit_backend.cpp`, `luajit/lua_patterns.cpp` only `if(TARGET luajit)`; PUBLIC `luajit` | engine/script/CMakeLists.txt:35-37,53-55 | all | 518, 523 |
| 97 | `script_physics` (script+physics), `script_media` (script+audio+platform_input) | engine/script_physics, engine/script_media | all | 523 |
| 98 | `engine_c*` static: 13 sources + `script_scene.cpp` (if script+luajit) + `macos/cocoa_surface.mm` + `test_state.cpp` (if test extension); PUBLIC include `engine/` and `include/`; links 13-16 modules | engine/engine_c/CMakeLists.txt:27-72 | all | 523 |
| 99 | `engine_c` defines: `ENGINE_BUILDING_LIBRARY=1`, MSVC `ENGINE_C_API=__declspec(dllexport)`, `ENGINE_C_UNLOAD_HOOK=0` (static) / `=1` (shared), `ENGINE_TEST_EXTENSION`, `ENGINE_C_WITH_IMPORTER`, `ENGINE_C_WITH_SCRIPT` | engine/engine_c/CMakeLists.txt:43-46,61,79,189 | all | 521 (ENGINE_BUILDING_LIBRARY and the dllexport define not named), 524 |
| 100 | `engine_c_noimport` (plain only, `ENGINE_C_WITH_IMPORTER=0`) | engine/engine_c/CMakeLists.txt:74-87 | all | 521 |
| 101 | Early `return()` of engine_c on unsupported platforms | engine/engine_c/CMakeLists.txt:5-7 | other | 510 (configurations) |

### 10. Shared engine library, generated link files, install

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 102 | `CMAKE_POSITION_INDEPENDENT_CODE ON`, `CMAKE_{CXX,C}_VISIBILITY_PRESET hidden`, `CMAKE_VISIBILITY_INLINES_HIDDEN ON` for every target when shared | CMakeLists.txt:56-59 | Linux, macOS | 524 |
| 103 | `engine_shared_collect`: every STATIC library of the module dirs (`foundation platform jobs text ecs spatial database storage net ui ui_window rhi renderer scene asset animation physics audio` + script, script_physics, asset_import), test targets excluded; fatal if flavors' counts differ | engine/engine_c/CMakeLists.txt:97-132,214-220 | all | 524 |
| 104 | `engine${suffix}` SHARED from the C API sources + `$<LINK_LIBRARY:WHOLE_ARCHIVE,...>` of the module libraries | engine/engine_c/CMakeLists.txt:178-192 | all | 524 (whole-archive not named) |
| 105 | Generated `engine_shared.map` version script (`ENGINE_<major> { global: ...; local: *; }`) from `abi/engine.exports`; parse rules (`version M.m`, `status unreleased`, symbol lines, fatal otherwise); `CMAKE_CONFIGURE_DEPENDS` on the exports file | engine/engine_c/CMakeLists.txt:134-165 | Linux | 524 |
| 106 | Generated `engine_shared.exported_symbols` (`_name` per line) + `-exported_symbols_list` | engine/engine_c/CMakeLists.txt:166-170,196 | macOS | 524 |
| 107 | Generated `engine_shared.def` (`EXPORTS`) as a source of `engine.dll`; import library unused | engine/engine_c/CMakeLists.txt:171-176,183 | Windows | 524 |
| 108 | `LINK_DEPENDS` on map/exported_symbols/def (relink when they change) | engine/engine_c/CMakeLists.txt:197,201,204 | all | 524/513 |
| 109 | `VERSION <major>.<minor>`, `SOVERSION <major>`, `OUTPUT_NAME engine${suffix}` (libengine.so.1 / libengine.1.dylib) | engine/engine_c/CMakeLists.txt:193 | all | 524 |
| 110 | `MACOSX_RPATH ON`, `INSTALL_NAME_DIR @rpath` | engine/engine_c/CMakeLists.txt:198 | macOS | 524, 533 |
| 111 | `engine_asan`/`engine_tsan`: sanitizer compile+link options PRIVATE; `engine_asan_runtime` | engine/engine_c/CMakeLists.txt:206-213 | all | 524 (Windows DLL copy: see row 57) |
| 112 | `install(DIRECTORY include/engine DESTINATION include COMPONENT engine_sdk FILES_MATCHING *.h)` (always, static or shared) | engine/engine_c/CMakeLists.txt:91 | all | 530 |
| 113 | `target_include_directories(engine INTERFACE BUILD_INTERFACE/INSTALL_INTERFACE)`; `install(TARGETS engine EXPORT EngineTargets LIBRARY/NAMELINK/RUNTIME bin/ARCHIVE lib COMPONENT engine_sdk)`; `install(EXPORT EngineTargets NAMESPACE engine:: DESTINATION lib/cmake/Engine)` | engine/engine_c/CMakeLists.txt:234-237 | all (shared) | 530 **(!)** Day 530 writes `lib/cmake/vse/vseConfig.cmake` (`find_package(vse)`); today a host calls `find_package(Engine)` from `lib/cmake/Engine` and gets `engine::engine`: an unannounced rename of the host-facing package |
| 114 | `configure_package_config_file(cmake/EngineConfig.cmake.in -> EngineConfig.cmake)`, `write_basic_package_version_file(EngineConfigVersion.cmake <major>.<minor>.0 SameMajorVersion)`, installed | engine/engine_c/CMakeLists.txt:233,238-240; cmake/EngineConfig.cmake.in | all (shared) | 530 (same rename note) |

### 11. Tests, labels, death tests (cmake/ helpers)

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 115 | `enable_testing()` unless compile-only | CMakeLists.txt:239-245 | all | 519 |
| 116 | `EnginePhaseMap.cmake`: `tests/phases.txt` parser (`<pattern> <phase>`, `test:`/`testopt:` globs, trailing `/`, `*` per segment, `flavors` lines skipped, conflicting phases fatal), label `phase<N>` | cmake/EnginePhaseMap.cmake:1-88 | all | 519 |
| 117 | `engine_discover_tests` = `catch_discover_tests(... PHASE_MAP PHASE_ROOT)` (skipped when compile-only) | cmake/EngineTestPhases.cmake:11-21 | all | 519 |
| 118 | `engine_label_tests(<name>...)`: phase label for non-Catch2 tests from `test:` lines, fatal if missing; `CMAKE_CONFIGURE_DEPENDS` on phases.txt | cmake/EngineTestPhases.cmake:23-42 | all | 519 |
| 119 | `engine_soak_tests(<name>...)`: add `soak` label | cmake/EngineTestPhases.cmake:44-57 | all | 506 (marker), 519 |
| 120 | `engine_soak_catch_test(<target> <case> SOURCE SUFFIX LABELS ENVIRONMENT)`: a second registration of one Catch2 case named `<case><suffix> [soak]` with `ENGINE_TEST_SOAK=1`, escaped spec (`\ , [`), phase from SOURCE, labels `phaseN soak <flavor>`, `SKIP_RETURN_CODE 4`; the short form stays discovered (7 call sites) | cmake/EngineTestPhases.cmake:59-86 | all | 506/519 **(!)** the marker `soak` as designed labels a case; CMake keeps BOTH forms (short run + `[soak]` run with `ENGINE_TEST_SOAK=1`); no day says the runner makes the second form |
| 121 | `engine_enable_death_tests(<t>)`: adds `tests/debug/support/death_test_child.cpp` to a test target (4 call sites in different test dirs) | cmake/EngineDeathTests.cmake:1-10 | all | **NONE** (the scan would not put a `tests/debug/support` file into another directory's executable; 517 covers only tests/debug) |
| 122 | Presets' `testPresets` with `outputOnFailure` (no test preset for `linux-nojit`) | CMakePresets.json:64-70 | all | 519 |

### 12. Configure-time checks

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 123 | `engine_fp_check_flags()`: fatal when `CMAKE_{C,CXX}_FLAGS[_<CONFIG>]` or linker flags contain `-ffast-math -Ofast -funsafe-math-optimizations -fassociative-math -freciprocal-math -ffinite-math-only -fno-signed-zeros -ffp-contract=fast/on -mrecip /fp:fast /fp:contract -fp-model=fast` | cmake/EngineFpCheck.cmake:1-46; CMakeLists.txt:222-223 | all | 528 |

### 13. Presets

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| 124 | Six configure presets (`linux`, `linux-nojit`, `windows-msvc`, `windows-clang-cl`, `macos-clang-x86_64`, `macos-clang-arm64`), generator Ninja, `binaryDir build/${presetName}`, host conditions, toolchain files for Windows | CMakePresets.json:4-55 | all | 510 |
| 125 | Six build presets | CMakePresets.json:56-63 | all | 510 |

Row count: 125.

---

## Inventory: the CMake test layer (tests/**/CMakeLists.txt, cmake/EngineTestPhases.cmake, EnginePhaseMap.cmake, EngineDeathTests.cmake, third_party/catch2/extras/Catch.cmake + CatchAddTests.cmake)

Read-only research, 2026-11-29. Line numbers are of the files at commit d52fa8c7. "Day" = the Phase 29 day (plans/phase-29-build-tool.md) that replaces the item;
**NONE** = no day names it; **WRONG/PARTIAL** = a day names it but its wording misses part of what CMake does.

Platforms: L = Linux, W = Windows (MSVC/clang-cl), M = macOS. Flavors: p = plain, a = asan, t = tsan.
Where a directory is added: root `CMakeLists.txt` adds the test dirs in three platform blocks (W 300-385, M 398-497, L 545-614); `tests/windows` only on W, `tests/macos` only on M, `tests/docgen` not on W, `tests/script_demo` returns early except on Linux.

### A. The machinery (cmake/ and the vendored Catch2 module)

| # | What | Where (file:line) | Platforms | Day |
|---|---|---|---|---|
| A1 | `engine_discover_tests(target ...)`: wraps `catch_discover_tests` adding `PHASE_MAP`/`PHASE_ROOT`; returns early (no tests registered) under `ENGINE_COMPILE_ONLY` | cmake/EngineTestPhases.cmake:16-21 | all | 519 (compile-only: 510/533) |
| A2 | `engine_label_tests(name...)`: phase label for a non-Catch2 test from its `test:` line; fatal if missing; adds phases.txt to `CMAKE_CONFIGURE_DEPENDS` | cmake/EngineTestPhases.cmake:26-42 | all | 519 |
| A3 | `engine_soak_tests(name...)`: appends `soak` label | cmake/EngineTestPhases.cmake:48-57 | all | 519 |
| A4 | `engine_soak_catch_test(target case SOURCE f [SUFFIX] [LABELS] [ENVIRONMENT])`: an *extra* test `"<case><suffix> [soak]"` running the exe on that one case (escapes `\ , [`), env `ENGINE_TEST_SOAK=1`, labels phase+`soak`+extra, `SKIP_RETURN_CODE 4`; skipped under compile-only | cmake/EngineTestPhases.cmake:66-86 | all | 519 **PARTIAL**: Day 506's marker `soak` reads as a label; the soak *form* is a second test of the same case with its own name, env and (rhi) its own cache dir |
| A5 | Phase map parser: `<pattern> <phase>` lines, `#` comments, `*` = one segment for files / any chars for `test:`, trailing `/` = subtree, `test:`/`testopt:` kinds, `flavors` lines skipped here; two different phases for one subject = fatal; label `phase<N>` | cmake/EnginePhaseMap.cmake:13-88 | all | 519 ("parser rules ported") |
| A6 | Death tests: `engine_enable_death_tests(t)` adds `tests/debug/support/death_test_child.cpp` (hidden `[.death-child]` case) to the target | cmake/EngineDeathTests.cmake:6-10; used tests/debug:78,187,248,295 | all | 517 (debug) / 509 (scan: a source outside the dir) **PARTIAL**: the scan rule "files of the directory" does not pick it up |
| A7 | `catch_discover_tests` POST_BUILD: runs `<exe> [TEST_SPEC] --list-tests --reporter json --out <tmp> --order lex` in the working dir; one ctest test per listed case; hidden (`[.]`) cases are not listed | third_party/catch2/extras/Catch.cmake:221-248; CatchAddTests.cmake:259-280 | all | 519 |
| A8 | Test command per case: `<exe> "<escaped name>"` (escapes `\ , [ ] ;`), name = `TEST_PREFIX`+name+`TEST_SUFFIX` | CatchAddTests.cmake:369-420 | all | 519 |
| A9 | Implicit properties on every discovered test: `WORKING_DIRECTORY` = the directory's binary dir (`CMAKE_CURRENT_BINARY_DIR`), `SKIP_RETURN_CODE 4` (no `SKIP_IS_FAILURE` used anywhere) | Catch.cmake:178-180,217-219; CatchAddTests.cmake:421-427 | all | 519 |
| A10 | Engine patch: `LABELS`/`ENVIRONMENT` lists in `PROPERTIES` take every following non-UPPER_CASE element; phase label from each case's `source-location.filename` relative to `PHASE_ROOT` (fatal when unmapped) | CatchAddTests.cmake:221-224,380-407,429-431 | all | 519 |
| A11 | Engine patch: phases.txt is a `LINK_DEPENDS` of every Catch2 target, so a map edit relinks and re-discovers | Catch.cmake:202-205 | all | 519 **WRONG**: Day 519 caches discovery "by the executable's hash"; a phases.txt change must re-label without a relink |
| A12 | `<target>_NOT_BUILT-<hash>` placeholder test when the listing file is missing | Catch.cmake:250-256 | all | 519 (implicit) |
| A13 | Options never used in tests/: `ADD_TAGS_AS_LABELS`, `EXTRA_ARGS`, `REPORTER`, `OUTPUT_DIR/PREFIX/SUFFIX`, `DL_PATHS`, `DL_FRAMEWORK_PATHS` (→ `ENVIRONMENT_MODIFICATION`), `TEST_PREFIX`, `DISCOVERY_MODE` (always POST_BUILD), `TEST_LIST`, `SKIP_IS_FAILURE` | Catch.cmake:166-172 | - | n/a (nothing to port) |
| A14 | Flavor of a target from its name (`_asan`/`_tsan`), `engine_flavor_label`, `ENGINE_FLAVOR_EXTRA_FILES`, the `engine_tests_<flavor>` aggregate build targets that `test-phase.sh` builds (outside scope, read for context) | cmake/EngineFlavorTargets.cmake:14-81; tests/debug:128,225,313,327 | all | **NONE** for the per-flavor build targets (Day 520 has `--no-build` but no "build only the selected flavors' tests") |
| A15 | `ENGINE_TEST_TMP_DIR = <build>/test-tmp` (crash dirs, pipeline caches, scratch work dirs) | CMakeLists.txt:248 | all | 521 |

### B. Catch2 test executables (one row per pattern; `F(...)` = one exe per flavor built through a helper function, flavor suffix `""`/`" [asan]"`/`" [tsan]"`, label = dir name or flavor)

All: link `Catch2::Catch2WithMain` (+`Threads::Threads` except W jobs/io/debug), no own `main`, compiled in the tests zone (exceptions on), unity per `ENGINE_UNITY_BUILD`. asan exes call `engine_asan_runtime` (W: POST_BUILD copy of `clang_rt.asan_dynamic-x86_64.dll`/`_dbg_` beside the exe, cmake/EngineCompilerOptions.cmake:29-36).

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| B1 | `foundation_base_tests` (34-35 files; + `gpu_driver_loading_test.cpp` only with Vulkan) links foundation_base; plain only; incl. tests/support | tests/foundation/CMakeLists.txt:8-49,74-76,95 | L W M | 515/519 |
| B2 | `foundation_tests` second exe in the same dir (file_io, window_backend, window_fullscreen + 9 Linux-only Wayland/X11 files; M without `platform`: file_io only) links platform+foundation; discovered **twice**: `~[window]~[x11]~[wayland]` and `[window],[x11],[wayland]` with `LABELS display` + `RESOURCE_LOCK display` | tests/foundation:55-72,80-88,96-99 | L W M | 522 **PARTIAL**: spec/509 "one Catch2 executable per test directory" cannot express two exes split by link set |
| B3 | `types_tests` F(p,a,t) | tests/types:4-29 | all (W: p,a) | 515 |
| B4 | `types_tests_portable`: same sources + `engine/foundation/int128.cpp`, define `ENGINE_FORCE_PORTABLE_INT128=1`, suffix `" [portable]"`, label types, plain only; not built with MSVC (built with clang-cl) | tests/types:35-41 | L M W(clang-cl) | 515/509 variant **PARTIAL**: Day 519 only knows flavor suffixes |
| B5 | `lang_tests`, `sync_tests`, `cstr_tests`, `foundation_sanitized_tests` F(p,a,t) on foundation_base; cstr adds `os_console_test.cpp` only when not Windows (a top-level file, not a platform dir) | tests/lang:3-26; sync:3-26; cstr:3-31 (cond. :8-10); foundation_sanitized:3-26 | all | 515; cstr's file condition **NONE** (scan infers platform by directory only) |
| B6 | `io_tests` F: L p,a,t on foundation_io+jobs; W p,a with extra `io_windows_test.cpp`; M p,a,t with `io_macos_test.cpp` (top-level files) | tests/io:4-74 | all | 515/522; platform-by-filename **NONE** |
| B7 | `settings_tests` F on foundation_settings; define `TEST_FIXTURE_DIR`; + `registry_store_windows_test.cpp` (W, top level) / `macos/user_defaults_store_macos_test.cpp` (M) | tests/settings:3-45 | all | 515/521 |
| B8 | `jobs_tests` F: L/M p,a,t; W p,a with `topology_windows_test.cpp` (top level); M adds `macos/thread_platform_macos_test.cpp`; incl. tests/support, tests/io | tests/jobs:5-58 | all | 522 |
| B9 | `text_tests` F; defines `TEXT_TEST_GOLDEN_DIR`, `TEXT_TEST_FONT_FILE` | tests/text:3-31 | all | 522/521 |
| B10 | `ecs_tests` F; sources include `../../game/ecs_bench/bench.cpp`, `alloc_counter.cpp` (replaces operator new); incl. game/ecs_bench | tests/ecs:3-41 | all | 523; outside-dir source **PARTIAL** (see D1) |
| B11 | `spatial_tests` F; includes `../ecs/alloc_counter.cpp`; incl. tests/ecs | tests/spatial:3-37 | all | 523 (D1) |
| B12 | `database_tests` F; `tsan_options.cpp` L/M only with per-source define `ENGINE_DATABASE_TSAN_SUPP` | tests/database:3-39 | all | 523/521 |
| B13 | `storage_tests` F, links storage + database_sqlite (name derived by string replace); incl. tests/database | tests/storage:3-41 | all | 523 |
| B14 | `physics_tests` F; + `../ecs/alloc_counter.cpp` + objects of two OBJECT libs `physics_fp_probe_project` / `_control` (same `fp_contract_probe.cpp` twice, `FP_PROBE_NAME=ProbeProject/ProbeControl`, control with `-O2 -ffp-contract=fast` (+`-mfma` on x64), not MSVC) | tests/physics:3-78 | all | 523 **NONE** for the twice-compiled probe with per-object options |
| B15 | `audio_tests` F; + `tools/asset_mint/audio_source.cpp`; `lsan_options.cpp` L only; defines `ENGINE_AUDIO_LSAN_SUPP`, `ENGINE_AUDIO_FIXTURES`, `ENGINE_AUDIO_TMP` (= binary dir) | tests/audio:3-68 | all | 523/521 |
| B16 | `audio_physics_tests` F | tests/audio_physics:3-25 | all | 523 |
| B17 | `net_tests` F and `net_tests[_asan/_tsan]_sockets` F (a second exe per flavor in the dir, label `+network`); W adds `wsa_error_map_windows_test.cpp`, `windows/socket_flags_windows_test.cpp`; else `errno_map_posix_test.cpp`, `socket_flags_posix_test.cpp` (top level) | tests/net:3-57 | all | 523 **PARTIAL** (two exes per dir, filename platform rule) |
| B18 | `asset_tests` F (+ 14 `tools/asset_mint/*.cpp`, headers listed as sources) links asset_import, asset, animation, physics, renderer_passes, renderer; `asset_tests[_asan/_tsan]_sockets` F label `+network` (note name order `asset_tests_asan_sockets`) | tests/asset:3-107 | all | 523 **PARTIAL** (D1, two exes per dir) |
| B19 | `animation_tests` F (+ 3 `tools/asset_mint/*.cpp`); incl. tools/asset_mint | tests/animation:4-31 | all | 523 (D1) |
| B20 | `ui_tests` F (+ `game/ui_demo/ui_demo_app.cpp`, `ui_script.cpp`); links ui + ui_window; define `UI_TEST_FONT_FILE`; M without ui_window drops 4 files (dead branch today) | tests/ui:3-66 | all | 522 (D1) |
| B21 | `rhi_tests` F: 56 files + 7 `game/*` files + generated header-check TUs + `tests/support/register_backends.cpp`, `crash_handler_listener.cpp`; `vulkan_*_test.cpp` filtered out without Vulkan; `dx12_*_test.cpp` W only and `macos/metal_*_test.mm` M only (top-level dx12 files); `lsan_options.cpp` L; defines `ENGINE_TEST_CRASH_DIR` (per target), `ENGINE_RHI_GOLDEN_DIR`, `ENGINE_RHI_DEMO_ASSET_DIR`, `ENGINE_RENDERER_DEMO_ASSET_DIR`, `ENGINE_TEXT_FONT_FILE`, `ENGINE_RHI_LSAN_SUPP`; env `ENGINE_RHI_CACHE_DIR=<tmp>/pipeline-cache/rhi_tests-<label>` (+M `MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=assert MTL_SHADER_VALIDATION=1 ENGINE_RHI_EXPECT_METAL_VALIDATION=1`); discovered twice (non-display / display+`RESOURCE_LOCK display`), M a third time `[archive]` without `MTL_SHADER_VALIDATION`; TEST_SPEC per flavor: asan `~[x11]`, tsan `~[gpu]` (L only; M tsan runs all) | tests/rhi:5-176 | all | 522 **PARTIAL**: no marker/`build.conf` key for "leave tag X out of flavor Y" or "env differs by tag" |
| B22 | `renderer_tests` F: 35 files + 3 `game/*` + generated header TUs + support files; links scene, ecs, renderer_passes, renderer, rhi_backends; defines `TEXT_TEST_FONT_FILE`, `ENGINE_RHI_LSAN_SUPP`, `SETTINGS_FIXTURE_DIR`, `ENGINE_TEST_CRASH_DIR`; env `ENGINE_RHI_CACHE_DIR=...renderer_tests-<label>` (+M Metal validation); TEST_SPEC asan `~[x11]`, tsan `~[gpu]` (L) | tests/renderer:3-100 | all | 522 (same gap as B21) |
| B23 | `scene_tests` F (+ `tools/asset_mint/level_source.cpp`, L `tests/renderer/lsan_options.cpp`, support files); 6 include dirs incl. game/renderer_demo, shaders; defines `ENGINE_TEST_CRASH_DIR`, `ENGINE_RHI_LSAN_SUPP`, `SPIKE_FONT_FILE`; env M Metal validation; TEST_SPEC tsan `~[gpu]` (L) | tests/scene:3-54 | all | 523 |
| B24 | `script_tests` F (+ `engine/script/luajit/luajit_smoke_test.cpp`, `tools/asset_mint/script_source.cpp`; `tsan_options.cpp` L/M with `ENGINE_SCRIPT_TSAN_SUPP`); only `if(TARGET luajit)`; soak form of the hostile-scripts case in **every** flavor | tests/script:4-64 | all | 523 |
| B25 | `script_physics_tests`, `script_media_tests` F; only with luajit | tests/script_physics:3-30; script_media:4-30 | all | 523 |
| B26 | `script_demo_tests` F, Linux only, luajit only: + `game/script_demo/demo_world.cpp` + **generated** `${CMAKE_BINARY_DIR}/game/script_demo/demo_script.cpp`; define `SCRIPT_DEMO_MINTED_DIR`; `add_dependencies(script_demo_minted)` | tests/script_demo:4-35 | L | 523/525 (the generated source and step) |
| B27 | `model_viewer_tests` plain only, label model_viewer | tests/model_viewer:3-7 | all | 523 |
| B28 | `shader_mint_tests` plain only, links shader_mint_lib (nlohmann/json), label shaders; defines `SHADER_MINT_ARGS_PROBE=$<TARGET_FILE:shader_mint_args_probe>`, `SHADER_MINT_TEST_DIR`; `shader_mint_args_probe` own `main` (helper program) | tests/shader_mint:5-15 | all | 525 |
| B29 | `docgen_tests` (p) and `docgen_tests_asan` (a) written out twice (no tsan); defines `DOCGEN_FIXTURE_DIR`, `DOCGEN_ENGINE_DIR`, `DOCGEN_CXX=${CMAKE_CXX_COMPILER}`, `DOCGEN_SYSROOT` (M: configure-time `xcrun --show-sdk-path`) | tests/docgen:5-41 | L M | 525/521 **PARTIAL**: `DOCGEN_CXX` is the compiler path, not a source path (521's list) |
| B30 | `debug_tests` F(p,a,t) L: 23 files + `tools/crash_extract/{envelope,minidump,resolve}.cpp` + death child; labels `<label>;crash`; defines `DEBUG_TEST_PLUGIN_PATH`, `ENGINE_SOURCE_DIR`, `ENGINE_CRASH_EXTRACT_PATH` (TARGET_FILE), `ENGINE_DEBUG_CHECKS=1 ENGINE_SLOW_CHECKS=1`; plain only also `ENGINE_PROGRAM_{RHI_DEMO,RHI_BENCH,RENDERER_DEMO,RENDERER_BENCH}` + build deps on those programs | tests/debug:246-278 | L | 517 |
| B31 | `debug_tests` W (p,a): another file list (Windows files at top level: `*_windows*.cpp`, `resource_guard_windows.cpp`, `hang_watchdog_windows.cpp`), links `dbghelp`, incl. tests/windows/support, link option `/STACK:8388608`; labels debug;crash / asan;crash | tests/debug:40-93 | W | 517/532 **PARTIAL**: `/STACK` and the per-platform file lists by name |
| B32 | `debug_tests` M (p,a,t): macOS list with `macos/*` and `resource_guard_macos.cpp`; `engine_dsym` on each; extra define `UNIVERSAL_PROGRAM_PATH` | tests/debug:149-198 | M | 517/533 |
| B33 | `debug_checks_off_tests` (p): `assert_checks_off_test.cpp`, `ENGINE_DEBUG_CHECKS=0 ENGINE_SLOW_CHECKS=0`, suffix `" [checks off]"`; L only when neither `ENGINE_FORCE_DEBUG_CHECKS` nor `_SLOW_CHECKS` | tests/debug:94-97,199-202,283-288 | all | 517 (variant), 521 (force options) |
| B34 | `debug_no_dsym_tests` (p) suffix `" [no dSYM]"`, no `engine_dsym` | tests/debug:204-206 | M | 517/533 |
| B35 | `debug_alloc_tests` F(p,a,t) `stack_trace_alloc_linux_test.cpp` + death child, link options `-Wl,--wrap=malloc,calloc,realloc`, suffixes `" [alloc count]"`, `" [alloc count] [asan]"`, `" [alloc count] [tsan]"` | tests/debug:293-304 | L | 517 **PARTIAL**: link options per exe and compound suffixes not named |
| B36 | `windows_os_tests` (p,a) with `WINDOWS_OS_PROBE_PATH=L"<exe>"` (wide literal) + dep; `TIMEOUT 60` | tests/windows:64-82 | W | 532 |
| B37 | `windows_platform_tests` (p,a): 5 files; `WINDOWED_PROBE_PATH` (L"…") and `_UTF8`; discovered twice `~[window]` / `[window]` + display + `RESOURCE_LOCK display`; `TIMEOUT 60` | tests/windows:85-107 | W | 532 |
| B38 | `windows_docgen_tests` (p,a) links docgen_lib; `CHILD_PROBE_PATH_UTF8`; `TIMEOUT 120` | tests/windows:110-127 | W | 532 |
| B39 | `macos_build_defs_tests` F with defines `ENGINE_TEST_EXPECT_ASAN/TSAN` = 0/1 per flavor | tests/macos:51-59 | M | 533 **PARTIAL**: a per-flavor define on a test target |
| B40 | `macos_os_tests` F with `ENGINE_TEST_CHILD=$<TARGET_FILE:macos_os_child>` | tests/macos:72-83 | M | 533 |
| B41 | `macos_window_tests`, `macos_input_tests`, `macos_transfer_tests` F (.mm), frameworks AppKit/QuartzCore/Carbon; label display + `RESOURCE_LOCK display` on the whole exe | tests/macos:86-117 | M | 533 |
| B42 | `engine_c_tests` F (status_map, height_map_pins, environment_usable, + importer: level_spawn, script_slots; plain only: L `surface_wayland_test.cpp`+`surface_input_test.cpp`, M/W `surface_input_test.cpp`); links engine_c, ui, ui_window; define `UI_TEST_FONT_FILE`; label engine_library;flavor | tests/engine_library:544-558,767 | all | 524 **PARTIAL**: files that join only the plain flavor |
| B43 | Per-case labels/tags used for selection but not as ctest labels: `[gpu]`, `[x11]`, `[wayland]`, `[window]`, `[archive]`, `[network]` (comment), hidden `[.]` | tests/rhi, renderer, scene, foundation, windows | all | 519 **PARTIAL** |

### C. Helper programs, libraries and objects built by test directories (not Catch2)

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| C1 | `tsan_canary` built with `-fsanitize=thread -g` in every tree (plain), incl. engine/foundation, no engine lib | tests/jobs:67-71 | L M | **NONE** (per-target sanitizer options outside the flavor model) |
| C2 | `fp_determinism_probe` own main, links physics | tests/physics:81-82 | all | 523 |
| C3 | `debug_test_plugin`: L `MODULE`, `UNITY_BUILD OFF`, `CXX_VISIBILITY_PRESET default`; W `MODULE` + `/INCREMENTAL:NO`; M `SHARED` (dylib, not bundle) + `engine_dsym` | tests/debug:67-71,175-178,272-274 | all | 517 **PARTIAL** (loadable-module kind, per-platform link options) |
| C4 | `debug_universal_program` M: `OSX_ARCHITECTURES x86_64;arm64` + dSYM | tests/debug:181-184 | M | 517/533 |
| C5 | POST_BUILD `strip -o debug_tests.stripped` (if `strip` found) + `ENGINE_FLAVOR_EXTRA_FILES` | tests/debug:308-313 | L | **NONE** |
| C6 | `windows_manifest_probe`, `windows_os_probe`, `windows_windowed_probe` (GUI), `windows_child_probe`: production compile options on test-dir programs | tests/windows:54-57,64-66,85-87,110-112 | W | 532 **PARTIAL**: tests zone gets exceptions by default; these opt into production options |
| C7 | OBJECT libs `windows_header_check`/`_planted` from a configure-time generated `.cpp` (glob of foundation headers minus platform/generated/unity dirs, `_platform.h`, `_linux.h`, gpu probe without Vulkan) + `header_uses.inc`; production options; `UNITY_BUILD OFF`; planted `EXCLUDE_FROM_ALL` | tests/windows:14-43 | W | **NONE** (generated TU + excluded-from-all target built by a test) |
| C8 | OBJECT libs `macos_header_apple_first/_last/_planted` generated `.mm` (same glob + frameworks first/last; planted with AssertMacros switch), all `EXCLUDE_FROM_ALL` | tests/macos:17-46 | M | **NONE** |
| C9 | `macos_production_options_planted` via `engine_add_foundation_layer` (an engine-zone library in tests/), `EXCLUDE_FROM_ALL` | tests/macos:63-64 | M | **NONE** |
| C10 | `macos_os_child` own main | tests/macos:72-73 | M | 533 |
| C11 | Header self-containment: configure-time `file(GENERATE)` one TU per `engine/rhi/*.h` / `engine/renderer/*.h` (glob, CONFIGURE_DEPENDS), compiled into every rhi/renderer test exe | tests/rhi:89-96; tests/renderer:50-57 | all | **NONE** (525's "any other custom command" covers build-time commands; these are configure-time generated sources) |
| C12 | ECS compile-fail checks at **configure** time: `try_compile` of `compile_fail/component_requirements.cpp` cases 0-7 and `compile_fail/query_terms.cpp` cases 0-9 (`-DCASE=n`, C++20, includes engine, engine/foundation); case 0 must compile, others must not, else configure fails | tests/ecs:43-75 | all | **NONE**; also the scan would sweep `compile_fail/*.cpp` into `ecs_tests` unless excluded |
| C13 | engine_library C hosts (each its own `main`, mostly `.c`, `LINKER_LANGUAGE CXX`, link `engine_c<flavor>` + Threads (+`m` on L), sanitizer flags applied directly with `ENGINE_ASAN/TSAN_COMPILE/LINK_OPTIONS`): per flavor p,a,t: host_c, host_cpp, host_runtime (tsan: `RUNTIME_NO_CRASH_CHILD=1`), host_physics, host_physics_joints, host_audio, audio_sample, host_audio_streams, host_audio_world, host_audio_live, host_script, script_sample (luajit only), physics_fuzz, physics_sample, host_resources; with importer: host_import (`IMPORT_DYNAMIC=0`, `HOST_IMPORT_TSAN`), host_character_world, host_script_character, host_script_instances, host_script_scene, host_glass_screen, host_terrain, host_instances; p,a only: host_offscreen, host_acceptance_scene; L X11: host_surface (p,a; `_GNU_SOURCE`, libX11 from `pkg_check_modules`, dl, m); host_scene + walk_around (L X11 p,a; M p,a,t Cocoa `.m`; W p,a Win32 + user32/gdi32/wtsapi32) with `LABEL_FONT_DIR/NAME`, `RES_DATA_DIR`, `GOLDEN_FILE`; M host_cocoa (`.m`, AppKit/QuartzCore/CoreVideo, `HOST_COCOA_DYNAMIC=0`); W host_win32 | tests/engine_library:209-555 | all | 524 **PARTIAL**: spec counts "37 executables" = the 37 `add_executable` call sites; expanded on Linux static that is ~86 executables |
| C14 | `--shared` only: `shared_link_probe` F (`BUILD_RPATH`), `engine_library_c_test` programs (dup_singletons ×3, crash_across_boundary, unload_after_jobs F, c_import_shared F, owner_release/wrong_free p,a, host_dl F, reload_cycles F (`ENGINE_LIB_FILE=$<TARGET_FILE_NAME>`, growth limit per flavor), destroy_waits F, load_runs_nothing p,a, other_crt (W `MSVC_RUNTIME_LIBRARY /MT(d)`), M cocoa_shared F); plugins `engine_shared_plugin` (C, default visibility, `WINDOWS_EXPORT_ALL_SYMBOLS`), `engine_dup_plugin` (links jobs, production options), `engine_fake_1..3` (`FAKE_MODE`); defines `ENGINE_LIB_PATH`, `PLUGIN_PATH`, `FAKE_*_PATH` from TARGET_FILE | tests/engine_library:16-49,69-182,787-836,860-867 | all | 524 (W `/MT`: **NONE**, 532 generic) |
| C15 | `abi_snapshot_gen` (C) | tests/engine_library:776-777 | all | 524/528 |
| C16 | `host_import_off` links `engine_c_noimport` (or engine_c when the build has no importer) | tests/engine_library:839-856 | all | 521/524 |
| C17 | Built but not tests: `engine_c_api_bench_static` (L), `engine_c_api_bench_shared` (`BUILD_RPATH`) | tests/engine_library:879-890 | L | 525 |
| C18 | `tutorial_clear_window` (L, X11) | tests/engine_library:894-898 | L | 524/525 |
| C19 | `shader_mint_args_probe` | tests/shader_mint:5-6 | all | 525 |
| C20 | Scratch CMake projects run by tests: `tests/windows/discovery` (`hello`), `tests/engine_library/consumer` (`find_package(Engine)`, `engine::engine`) | tests/windows/discovery/CMakeLists.txt:1-5; engine_library/consumer/CMakeLists.txt:1-6 | W / L M | 529 (+536) / 530 |
| C21 | Windows ASan runtime: POST_BUILD copy of the two clang_rt.asan DLLs beside every asan exe (`engine_asan_runtime`; needed before discovery runs the exe) | cmake/EngineCompilerOptions.cmake:29-36; ~40 call sites | W | **NONE** explicit (532 says "asan" only) |

### D. Compile definitions and include directories of test targets (merged)

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| D1 | Sources from outside the test directory: `tools/asset_mint/*.cpp` (asset 14, animation 3, scene 1, script 1, audio 1), `game/renderer_demo/*`, `game/ui_demo/*`, `game/common/*` (rhi, renderer, ui), `game/ecs_bench/bench.cpp` (ecs), `tests/ecs/alloc_counter.cpp` (spatial, physics), `tools/crash_extract/*.cpp` (debug), `engine/script/luajit/luajit_smoke_test.cpp` (script), `engine/foundation/int128.cpp` (types portable), `tests/renderer/lsan_options.cpp` (scene), `tests/support/register_backends.cpp`+`crash_handler_listener.cpp` (rhi, renderer, scene), `tests/debug/support/death_test_child.cpp`, generated `demo_script.cpp` | see B rows | all | 509 has a `sources` key, but **NONE** of 515-523 says these test `build.conf`s are written; spec's scan rule ("files without an entry point form its Catch2 executable") gets every one of these wrong |
| D2 | Include dirs on test targets: own dir; `tests/support`, `tests/io`, `tests/rhi`, `tests/renderer`, `tests/text`, `tests/ui`, `tests/ecs`, `tests/database`, `tests/windows/support`; `game/{common,renderer_demo,ui_demo,ecs_bench,script_demo}`; `tools/asset_mint`, `tools/crash_extract`; `shaders`; `engine/foundation` (plugin, canary, probes); `ENGINE_PUBLIC_INCLUDE_DIR`, `engine` (C hosts); `ENGINE_VULKAN_HEADERS_DIR` (W header check) | all B/C rows | all | 509 **PARTIAL** (the scan resolves engine includes by the gate's rules; test-side include roots are not mentioned) |
| D3 | Path defines (source tree): `TEXT_TEST_GOLDEN_DIR`, `TEXT_TEST_FONT_FILE`, `UI_TEST_FONT_FILE`, `SPIKE_FONT_FILE`, `ENGINE_TEXT_FONT_FILE`, `TEST_FIXTURE_DIR`, `SETTINGS_FIXTURE_DIR`, `DOCGEN_FIXTURE_DIR`, `DOCGEN_ENGINE_DIR`, `ENGINE_RHI_GOLDEN_DIR`, `ENGINE_RHI_DEMO_ASSET_DIR`, `ENGINE_RENDERER_DEMO_ASSET_DIR`, `ENGINE_RHI_LSAN_SUPP`, `ENGINE_AUDIO_LSAN_SUPP`, `ENGINE_AUDIO_FIXTURES`, `ENGINE_DATABASE_TSAN_SUPP`, `ENGINE_SCRIPT_TSAN_SUPP` (per source file), `ENGINE_SOURCE_DIR`, `IMPORT_FIXTURE`, `FIXTURE_DIR`, `GOLDEN_FILE`, `LABEL_FONT_DIR/NAME` | B/C rows | all | 521 |
| D4 | Path defines (build tree): `ENGINE_TEST_CRASH_DIR=<tmp>/crash-dumps/<target>`, `ENGINE_AUDIO_TMP`, `SHADER_MINT_TEST_DIR`, `SCRIPT_DEMO_MINTED_DIR`, `RES_DATA_DIR`, `CRASH_DUMP_DIR`, `UNLOAD_DUMP_DIR`, `RUNTIME_DUMP_DIR`, `NOT_A_LIBRARY_PATH` | B/C rows | all | 521 |
| D5 | Built-program path defines (`$<TARGET_FILE:...>`) + `add_dependencies` build order: `DEBUG_TEST_PLUGIN_PATH`, `ENGINE_CRASH_EXTRACT_PATH`, `ENGINE_PROGRAM_RHI_DEMO/_BENCH`, `ENGINE_PROGRAM_RENDERER_DEMO/_BENCH`, `UNIVERSAL_PROGRAM_PATH`, `SHADER_MINT_ARGS_PROBE`, `WINDOWS_OS_PROBE_PATH` (wide `L"..."`), `WINDOWED_PROBE_PATH(_UTF8)`, `CHILD_PROBE_PATH_UTF8`, `ENGINE_TEST_CHILD`, `ENGINE_LIB_PATH`, `PLUGIN_PATH`, `FAKE_OTHER_MAJOR_PATH`, `FAKE_LYING_TABLE_PATH`, `FAKE_NO_ENTRY_PATH`, `ENGINE_LIB_FILE` (file name only) | tests/debug, shader_mint, windows, macos, engine_library | all | 521 **PARTIAL**: its list is source paths; paths of other built targets and the build-order edge they imply are not named |
| D6 | Non-path defines: `ENGINE_FORCE_PORTABLE_INT128=1`, `ENGINE_DEBUG_CHECKS`/`ENGINE_SLOW_CHECKS` = 1 or 0, `FP_PROBE_NAME`, `ENGINE_TEST_EXPECT_ASAN/TSAN` (per flavor), `IMPORT_DYNAMIC`, `HOST_IMPORT_TSAN` (per flavor), `OWNER_WRONG_FREE`, `RUNTIME_NO_CRASH_CHILD` (tsan), `RESIDENT_GROWTH_LIMIT_KIB` (per flavor), `FAKE_MODE`, `HOST_COCOA_DYNAMIC`, `_GNU_SOURCE`, `DOCGEN_CXX`, `DOCGEN_SYSROOT` | B/C rows | all | 509 (`[variant]`/defines) / 517 / 524 **PARTIAL**: per-flavor values of one define are not a variant |
| D7 | Configure-time probes inside test dirs: `find_program(strip)`, `find_program(nawk original-awk)`, `find_package(Git)`, `find_program(bash)` (fatal without; W: next to git), `pkg_check_modules(x11)`, `execute_process(xcrun --show-sdk-path)`, `CMAKE_LINKER` → `llvm-readobj`/`link.exe /dump` | tests/debug:114-119,308; test_phase_script:6-20,227,244; engine_library:189-195; docgen:17-20 | all | 511 **PARTIAL** (bash, git, strip, nawk, readobj/dumpbin are not in 511's probe list) |
| D8 | Configure-time file ops: `file(COPY fixtures)` (phase_labels), `file(WRITE not_a_library.so)`, `file(MAKE_DIRECTORY)` + `file(CREATE_LINK awk)`, generated `.cpp`/`.mm` (C7, C8, C11) | tests/phase_labels:124; engine_library:794; test_phase_script:229-231 | all | **NONE** (except via 529's port of the checks) |
| D9 | Build-time custom command: mint `resource_data/` with `cmake -P mint_resources_data.cmake` (`TOOL=$<TARGET_FILE:asset_mint>`), target `engine_resource_data` (empty under compile-only); custom target `engine_abi_snapshot_update` (`cmake -P abi_snapshot_update.cmake`) | tests/engine_library:198-208,782-783 | all | 525 / 528 |

### E. add_test entries that are not Catch2 discovery

Every one of these also gets `engine_label_tests` (phase label from its `test:` line) unless noted. Script tests run `${CMAKE_COMMAND} -D... -P <script>`.

| # | Test name(s) | Command | Properties | Platforms | Day |
|---|---|---|---|---|---|
| E1 | `types_cross_syntax_windows`, `_macos` | `cmake -DTRIPLE -DROOT -P tests/types/cross_syntax/check_types_cross_syntax.cmake` | - | L (dir on all; W/M too) | 529 |
| E2 | `settings_backend_lists`, `settings_backend_lists_planted`, `settings_cross_syntax_windows/_macos` | `-P tests/settings/check_settings_backend_lists.cmake` (planted `-DBACKEND_FILE=cross_syntax/planted_backend.md`); `-P cross_syntax/check_settings_cross_syntax.cmake` | planted `WILL_FAIL` | all | 529 |
| E3 | `net_backend_lists`, `_planted` | `-P tests/net/check_net_backend_lists.cmake` (`-DBACKEND_FILE=planted_backend.md`) | planted `WILL_FAIL` | all | 529 |
| E4 | `audio_backend_lists`, `_planted` | `-P tests/audio/check_audio_backend_lists.cmake` (planted file of tests/io) | planted `WILL_FAIL` | all | 528 |
| E5 | `io_backend_lists`, `_planted`, `io_cross_syntax_windows/_macos` (cross-syntax L only) | `-P tests/io/check_io_backend_lists.cmake`; `-P cross_syntax/check_io_cross_syntax.cmake` | planted `WILL_FAIL` | all / L | 529 |
| E6 | `window_backend_lists`, `_planted` | `-P tests/foundation/check_window_backend_lists.cmake` (`planted/planted_window_backend.md`) | planted `WILL_FAIL` | all | 529 |
| E7 | `rhi_lifecycle_lists`, `rhi_cross_syntax_windows/_macos` | `-P tests/rhi/check_lifecycle_list.cmake`; `-P cross_syntax/check_rhi_cross_syntax.cmake` | - | all | 529 |
| E8 | `metal_validation_planted` | `cmake -DPROGRAM=<metal_validation_planted> -P tests/rhi/macos/run_validation_planted.cmake` | `ENVIRONMENT MTL_DEBUG_LAYER=1;...=assert`, `SKIP_REGULAR_EXPRESSION`, `PASS_REGULAR_EXPRESSION`, `FAIL_REGULAR_EXPRESSION` | M | 529 (533) |
| E9 | `metal_autorelease_pools` | `cmake -DPROGRAM=<rhi_tests> -P tests/rhi/macos/run_autorelease_pools.cmake` | env `OBJC_DEBUG_MISSING_POOLS=YES;ENGINE_RHI_PRINT_TEST_THREAD=1;ENGINE_RHI_CACHE_DIR=...;ENGINE_TEST_SOAK=1`, SKIP_ and PASS_REGULAR_EXPRESSION | M | 529 |
| E10 | `tsan_canary_detects_race` | `tsan_canary` | `PASS_REGULAR_EXPRESSION "ThreadSanitizer: data race"`, `LABELS tsan`, M `ENVIRONMENT TSAN_OPTIONS=abort_on_error=0` | L M | 519 (C1 NONE) |
| E11 | `physics_fp_determinism_probe` | `fp_determinism_probe` | `PASS_REGULAR_EXPRESSION "...hash 50e1be9251ea408f contraction=off denormals=kept"` | all | 519/523 |
| E12 | `physics_fp_flags_check` | `cmake -DSOURCE_DIR -P tests/physics/fp_flags_check.cmake` (fixture `fp_flags_planted.cmake`) | - | all | 528 |
| E13 | Soak forms (A4): `"<hostile case> [soak]"` (+`[asan]`/`[tsan]` before ` [soak]`), `"Snapshot: the cost of a voice ... [soak]"`, 2 physics stress cases, 2 renderer instance cases, rhi `"Resets in a loop ... [soak]"` (its own cache dir `-soak`) | `<exe> "<escaped case>"` | `ENVIRONMENT ENGINE_TEST_SOAK=1 [+ env]`, `LABELS phaseN;soak[;flavor]`, `SKIP_RETURN_CODE 4` | all | 519 (A4 PARTIAL) |
| E14 | `debug_stack_trace_stripped` | `debug_tests.stripped "In a stripped binary the frames fall back to module and offset"` | `ENVIRONMENT ENGINE_EXPECT_STRIPPED_BINARY=1`, `LABELS debug` | L | **NONE** (C5) |
| E15 | `debug_no_network_<bin>` for debug_tests (F), debug_alloc_tests, crash_extract, rhi_demo, rhi_bench, renderer_demo, renderer_bench | `cmake -DBINARY=$<TARGET_FILE> -P tests/debug/check_no_network.cmake` | flavor label via `engine_flavor_label`, `SKIP_REGULAR_EXPRESSION "readelf not found"` | L | 528 |
| E16 | `debug_no_network_check_clean`, `_planted`, `_imports_planted`, `_defines_clean` | `-DREADELF_TEXT_FILE=fixtures/*.txt -P check_no_network.cmake` | `LABELS debug`, PASS_REGULAR_EXPRESSION on the planted ones | L | 528 |
| E17 | W: `debug_no_network_<bin>` (debug_tests[_asan], debug_checks_off_tests, rhi_demo, rhi_bench, renderer_demo, renderer_bench) and `debug_no_network_check_windows_{clean,planted_library,planted_delay_function}` | `-DBINARY -DDUMP_TOOL=<link.exe or llvm-readobj> -P check_no_network_windows.cmake`; `-DIMPORTS_TEXT_FILE` | `SKIP_REGULAR_EXPRESSION "no import dump tool found"`, PASS_REGULAR_EXPRESSION (multi-line `[ \n]+`) | W | 528 |
| E18 | M: `debug_no_network_<bin>` (debug_tests F, checks_off, crash_extract), `debug_no_network_check_macos_{clean,planted_library,planted_class}` | `-P check_no_network_macos.cmake` (otool, nm) | `SKIP_REGULAR_EXPRESSION "otool or nm not found"`, PASS_REGULAR_EXPRESSION | M | 528 |
| E19 | `debug_backend_lists`, `_clean`, `_planted`, `_planted_count` (all three platforms) | `-DROOT=<tree or fixtures/backend_lists/good|bad> -P tests/debug/check_backend_lists.cmake` | `LABELS debug`; planted `WILL_FAIL`; count `PASS_REGULAR_EXPRESSION` | all | 528 |
| E20 | `debug_cross_syntax_windows/_macos` | `-P tests/debug/cross_syntax/check_cross_syntax.cmake` | `LABELS debug`, `SKIP_REGULAR_EXPRESSION "clang\\+\\+ not found"` | L | 528 |
| E21 | `windows_header_check`, `windows_header_planted` | `cmake --build <build> --target windows_header_{check,planted}` | `RESOURCE_LOCK build_tree`; planted `PASS_REGULAR_EXPRESSION` on the compiler error (cl / clang-cl wording) | W | **NONE** |
| E22 | `windows_manifest` | `windows_manifest_probe` | `PASS_REGULAR_EXPRESSION "active code page 65001; DPI awareness per-monitor-v2"` (manifest embedding: engine.manifest) | W | 532 |
| E23 | `windows_toolchain_discovery_msvc`, `_clang_cl` | `cmake -DTOOLCHAIN=cmake/toolchains/windows-<tc>.cmake -DWORK -DPROJECT_SOURCE=discovery -DNINJA -P tests/windows/discovery/check.cmake` | `PASS_REGULAR_EXPRESSION "discovery ok: hello from"` | W | 529 (532, 536) |
| E24 | `macos_header_apple_first`, `_apple_last`, `_planted`, `macos_production_options_planted` | `cmake --build <build> --target <obj lib>` | `RESOURCE_LOCK build_tree`; planted ones `PASS_REGULAR_EXPRESSION` on clang's error | M | **NONE** |
| E25 | `test_phase_labels` (+ `-DCHECK_FLAVORS -DPLATFORM -DBUILT_FLAVORS [-DCHECK_UNUSED on L] -DCURRENT_PHASE_FILE -DSIDE_PHASES_FILE`) and 12 planted/clean cases (`_planted_above_current`, `_no_side_phase`, `_stale_side_phase`, `_empty_current`, `_clean`, `_unlabeled`, `_doubled`, `_extra_flavor`, `_missing_flavor`, `_built_flavors`, `_platform_linux`, `_platform_windows`) | `cmake -DCTEST=<ctest> -DBUILD_DIR=<build or copied fixture> -DMAP -P tests/phase_labels/check.cmake`; fixtures are `CTestTestfile.cmake` trees read through `ctest -N` | PASS_REGULAR_EXPRESSION on the planted ones; `_built_flavors` also FAIL_REGULAR_EXPRESSION | all | 529 **PARTIAL**: the fixtures are CTest's own file format and must be rewritten for the new runner |
| E26 | `test_phase_script_<case>` ×35 via `phase_script_case` / `phase_script_refuses` (+`bad_side_phases`, 5 refusals) | `cmake -DBASH -DSCRIPT=scripts/test-phase.sh -DBUILD -DARGS -DEXPECT_PHASES -DCTEST_ARGS [-DEXPECT_DISPLAY -DSIDE_FILE | -DEXPECT_FAIL_TEXT] -P tests/test_phase_script/check.cmake` (compares the script's count with `ctest -N` label filters); case set differs per platform (W/M/L explicit_* phases) | - | all | 520/529 |
| E27 | `test_phase_script_module_map_paths` | `-P module_map_paths.cmake` | - | all | 529 |
| E28 | `test_phase_script_flavors_partition_<phase>` (L 2 4 5; W 0 10 13; M 0 16 21) | `-P partition.cmake` | - | all | 529 |
| E29 | `test_phase_script_flavor_targets`, `_planted` | `cmake -DBUILD -DCTEST -P flavor_targets.cmake` (every test's program built by its flavor's `engine_tests_<flavor>` target) | planted PASS_REGULAR_EXPRESSION | all | 529 **PARTIAL** (A14: no day builds per-flavor aggregate targets) |
| E30 | `test_phase_script_build_plan_{plain,asan,all}`, `_build_plan_env` | `bash scripts/test-phase.sh --dry-run --build-dir <b> 0 --flavor X --jobs N` (env `CMAKE_BUILD_PARALLEL_LEVEL=2` via `cmake -E env`) | PASS_REGULAR_EXPRESSION `would build: ... cmake --build ... --target engine_tests_*`, SKIP_REGULAR_EXPRESSION | all | 520 **PARTIAL** (asserts CMake's build command) |
| E31 | `test_phase_script_long_warning`, `_long_warning_bwk_awk` (if nawk, not W; PATH override via `cmake -E env`), `_long_quiet` | `bash scripts/test-phase.sh --build-dir <b> --report-long fixtures/long_tests.xml` (ctest JUnit) | PASS_REGULAR_EXPRESSION depends on `CMAKE_BUILD_TYPE`; `_long_quiet` FAIL_REGULAR_EXPRESSION "WARNING" | all | 520 **PARTIAL** (runner must write the JUnit-like durations the warning reads) |
| E32 | `test_phase_script_base` (if git) | `cmake -DBASH -DSCRIPT -DBUILD -DGIT -DWORK -P base.cmake` (planted git history) | - | all | 520/529 |
| E33 | `engine_shared_option` | `cmake -DCACHE=<build>/CMakeCache.txt -DROOT -P tests/engine_library/check_option.cmake` | `LABELS engine_library` | L M | 528 (checks CMake's cache: must check `vsebuild configure`/choices file) |
| E34 | `engine_shared_link_probe[_asan/_tsan]` | probe program, or stub `cmake -E echo "skipped: <why>"` | `LABELS engine_library;flavor`; stub `SKIP_REGULAR_EXPRESSION "skipped: "` | L M | 524 / stubs **NONE** |
| E35 | `engine_install_consumer` | `cmake -DBUILD_DIR -DSOURCE_DIR -DWORK -P install_consumer.cmake` (installs, builds `consumer/` with CMake) or stub | stub SKIP_REGULAR_EXPRESSION | L M | 528/530 |
| E36 | `engine_library_c_test` tests (C14 list): program, or `cmake -DPROGRAM -P macos/run_cocoa_host.cmake` (WRAP), or stub | per call: `PASS_REGULAR_EXPRESSION`, `WILL_FAIL` (planted), `ENVIRONMENT`, stub `SKIP_REGULAR_EXPRESSION "skipped: "`; `LABELS engine_library;flavor` | all | 524 / stubs **NONE** |
| E37 | `engine_c_host`, `_host_cpp`, `_runtime` (asan `ASAN_OPTIONS=handle_segv=0`), `_physics`, `_physics_joints`, `_audio`, `_audio_sample`, `_audio_streams`, `_audio_world`, `_audio_live`, `_script`, `_script_sample` (+`"engine_c_script_sample<sfx> [soak]"`, `ENGINE_TEST_SOAK=1`, soak label), `_physics_sample`, `_physics_fuzz`, `_resources`, `_import`, `_character_world`, `_script_character`, `_moving_instances`, `_script_scene`, `_glass_screen`, `_terrain`, `_instances` (each ×flavor suffix `_asan`/`_tsan`) | the host program | `PASS_REGULAR_EXPRESSION "<host>: (ok|skipped)"`, `TIMEOUT` 300/600 (W asan script_sample 1800), asan `ASAN_OPTIONS=detect_leaks=0`, tsan skip env (`HOST_GLASS_SCREEN_SKIP=1`, `HOST_TERRAIN_SKIP=1`, `HOST_INSTANCES_SKIP=1`, `HOST_SCRIPT_SCENE_NO_PICTURE=1`) | all | 524 |
| E38 | `engine_c_offscreen[_asan]`, `engine_c_acceptance_scene[_asan]`, W `engine_c_offscreen_vulkan*`, `engine_c_acceptance_scene_vulkan*` (same exe, env `HOST_SURFACE_API=vulkan` + genex `ASAN_OPTIONS`) | host program | PASS_REGULAR_EXPRESSION, TIMEOUT 300/600, ENVIRONMENT (M Metal validation; asan detect_leaks=0) | all | 524/532 |
| E39 | `engine_c_surface[_asan]`, stub `engine_c_surface_tsan` | host_surface | PASS_REGULAR_EXPRESSION, asan env; stub SKIP_REGULAR_EXPRESSION | L | 524 / stub **NONE** |
| E40 | `engine_c_scene*`, `engine_c_walk_around*` (`--frames 40`), `engine_c_walk_around_offscreen*` (`--frames 40 --offscreen`); W ×{d3d12,vulkan} `engine_c_scene_<api>*` with `HOST_SURFACE_API=<api>`, label display, `RESOURCE_LOCK display` | host_scene / walk_around with args | PASS_REGULAR_EXPRESSION; env (M Metal; L asan detect_leaks=0) | all | 524/532 |
| E41 | `engine_c_cocoa*` | `cmake -DPROGRAM -P macos/run_cocoa_host.cmake` | env Metal validation + `OBJC_DEBUG_MISSING_POOLS=YES`, PASS_REGULAR_EXPRESSION | M | 529/533 |
| E42 | `engine_c_surface_win32*` | host_win32 | label display, `RESOURCE_LOCK display`, PASS_REGULAR_EXPRESSION | W | 532 |
| E43 | `engine_abi_snapshot` | `cmake -DGENERATOR=<abi_snapshot_gen> -DSNAPSHOT=abi/engine_api.snapshot -P abi_snapshot_check.cmake` | LABELS engine_library | all | 528 |
| E44 | `engine_c_import_off` | host_import_off | PASS_REGULAR_EXPRESSION | all | 524 |
| E45 | `engine_c_header_ios` | `cmake -DCOMPILER=<cc> -DINCLUDE -DSOURCE=ios_header_tu.c -P ios_header_check.cmake` | LABELS engine_library | M | 529 |
| E46 | `engine_tutorial_loading`, `engine_tutorial_loading_matches_doc` | tutorial_clear_window; `cmake -DPROGRAM -DDOC -P tutorial_doc_check.cmake` | PASS_REGULAR_EXPRESSION; `LABELS engine_library;docs` | L | 524 / 529 |
| E47 | `engine_h_covers_table` | `cmake -DC_HEADER -DCXX_HEADER -P engine_h_coverage.cmake` | LABELS engine_library | all | 528 |

### F. Test properties (every distinct kind)

| # | Property | Values seen | Used by | Day |
|---|---|---|---|---|
| F1 | `LABELS` | `phase<N>` (always); flavor `asan`/`tsan`; directory/topic labels on Catch2 executables (`types lang sync cstr io jobs text ecs spatial database storage physics audio audio_physics net ui rhi renderer scene asset animation script script_physics script_media script_demo model_viewer shaders docgen settings debug windows macos engine_library`; `foundation` on foundation_sanitized; foundation_base_tests and foundation_tests none); `crash` (all debug Catch2 exes), `display`, `network`, `soak`, `docs` (one test), `debug`, `engine_library` | ~all tests | 519 **PARTIAL**: Day 519 lists phase, flavor, soak, display, crash, docs only; the directory labels and `network`, `debug`, `engine_library`, `shaders`, `docgen`, `windows`, `macos` are missing, though the definition of done demands the same labels |
| F2 | `ENVIRONMENT` | `ENGINE_RHI_CACHE_DIR=...` per exe/label; Metal `MTL_*`; `ENGINE_RHI_EXPECT_METAL_VALIDATION=1`; `ENGINE_TEST_SOAK=1`; `ENGINE_EXPECT_STRIPPED_BINARY=1`; `TSAN_OPTIONS=abort_on_error=0`; `ASAN_OPTIONS=detect_leaks=0` / `handle_segv=0`; `HOST_SURFACE_API`; `HOST_*_SKIP=1`; `OBJC_DEBUG_MISSING_POOLS=YES`; `ENGINE_RHI_PRINT_TEST_THREAD=1`; generator-expression value (W) | rhi, renderer, scene (discovered), soak forms, ~45 engine_library tests, canary, metal tests, stripped | 519 |
| F3 | `PASS_REGULAR_EXPRESSION` | output must match (multi-line with `.*`, `[ \n]+`) | ~70 tests on Linux (every engine_library host, phase_labels planted, test_phase_script build/long, debug no-network planted, canary, fp probe, W/M header & discovery checks) | **NONE**: not a marker key (Day 506) and not in the runner's list (Day 519) |
| F4 | `FAIL_REGULAR_EXPRESSION` | output must not match | `metal_validation_planted`, `test_phase_labels_built_flavors`, `test_phase_script_long_quiet` | **NONE** |
| F5 | `SKIP_REGULAR_EXPRESSION` | output → skipped | stubs (`skipped: `, ~30 on a static Linux tree), `debug_no_network_*` (readelf/otool/dump tool missing), debug cross-syntax (`clang++ not found`), metal tests, build_plan | **NONE** (Day 519 has only `skip_return_code`) |
| F6 | `SKIP_RETURN_CODE` | `4` | every Catch2 test (implicit) and every soak form | 519 |
| F7 | `WILL_FAIL` | TRUE | `settings/net/audio/io/window/debug_backend_lists_planted`, `engine_dup_singletons_planted`, `engine_owner_wrong_free_planted[_asan]` | 519 |
| F8 | `TIMEOUT` | 60 (windows os/platform), 120 (windows docgen), 300, 600, 1800 (W asan script_sample, soak script_sample) | W Catch2 exes; ~25 engine_library tests per flavor | 519 |
| F9 | `RESOURCE_LOCK` | `display` (window tests: foundation, rhi, windows, macos window/input/transfer, engine_c scene/win32 on W), `build_tree` (W/M header-build tests) | ~ the display halves + 6 build tests | 519 (`lock=<name>`) |
| F10 | `WORKING_DIRECTORY` | never set explicitly; ctest's default = the directory's binary dir (Catch2 discovery passes it) | all | 519 |
| F11 | Not used anywhere in tests/: `RUN_SERIAL`, `FIXTURES_SETUP/CLEANUP/REQUIRED`, `DEPENDS`, `COST`, `PROCESSORS`, `DISCOVERY_TIMEOUT`, `TIMEOUT_AFTER_MATCH`, `ENVIRONMENT_MODIFICATION`, `REQUIRED_FILES`, `DISABLED`; no default test timeout configured (only `enable_testing()`, no `include(CTest)`) | - | - | n/a (Day 519's `serial` key has no current user) |
| F12 | Catch2 discovery parameters used: `TEST_SUFFIX` (`""`, `" [asan]"`, `" [tsan]"`, `" [portable]"`, `" [checks off]"`, `" [no dSYM]"`, `" [alloc count]"`, `" [alloc count] [asan]"`, `" [alloc count] [tsan]"`), `TEST_SPEC` (`~[window]~[x11]~[wayland]`, `[window],[x11],[wayland]`, `~[window]`, `[window]`, `[archive]`, `~[...]~[archive]<flavor spec>`, flavor specs `~[x11]` asan and `~[gpu]` tsan), `PROPERTIES` | ~75 discovery calls | 519 **PARTIAL** (non-flavor suffixes; per-flavor exclusion; one exe registered twice with complementary specs) |

### Summary

**Executables per test directory, Linux, default static configure (asan and tsan found), expanded from the CMake loops** (Catch2 exes / own-main programs / other built artifacts):

| Directory | Catch2 | programs | other |
|---|---|---|---|
| foundation | 2 (plain) | 0 | |
| types | 4 (3 flavors + portable) | 0 | |
| lang, sync, cstr, foundation_sanitized | 3 each (12) | 0 | |
| io, settings, text, ecs, spatial, database, storage, audio, audio_physics, ui, rhi, renderer, scene, animation, script, script_physics, script_media, script_demo | 3 each (54) | 0 | 2 generated header-TU sets (rhi, renderer) |
| jobs | 3 | 1 (tsan_canary) | |
| physics | 3 | 1 (fp_determinism_probe) | 2 OBJECT libs |
| net, asset | 6 each (12) | 0 | |
| debug | 7 (debug_tests ×3, checks_off, alloc ×3) | 0 | 1 MODULE plugin, 1 stripped copy |
| docgen | 2 | 0 | |
| model_viewer | 1 | 0 | |
| shader_mint | 1 | 1 (args probe) | |
| engine_library | 3 (engine_c_tests) | ~83 (C hosts ×flavor, abi_snapshot_gen, host_import_off, bench, tutorial) | 1 custom command (resource_data), 1 custom target; with `--shared` about +25 programs and 5 shared libraries |
| phase_labels, test_phase_script | 0 | 0 | fixture copies |
| **Linux total** | **~110** | **~87** | |
| windows (W only) | 6 (os, platform, docgen ×p,a) | 4 probes | 2 OBJECT libs (generated) + scratch CMake project |
| macos (M only) | 15 (build_defs, os, window, input, transfer ×3) | 1 (os_child) | 3 generated OBJECT libs, 1 planted foundation-layer lib |
| debug on W / M | 3 / 6 | 0 / 1 (universal) | plugin MODULE / SHARED + dSYM |

The spec's "tests/engine_library, 37 executables" and "tests/debug, 9" are the counts of `add_executable` call sites (37 and 9), not of executables built.

**Non-Catch2 tests (add_test outside discovery), Linux static default:** about 240: engine_library ~121 (of them ~30 skipped stubs), test_phase_script ~55, phase_labels 13, debug 20, the backend-list and cross-syntax checks of io/settings/rhi/net/audio/foundation/types 19, physics 2, jobs 1, plus 9 soak forms of Catch2 cases. Windows adds 5 tests/windows checks and its own debug set (14); macOS adds 4 header/production build tests, 2 Metal tests, its debug set and `engine_c_header_ios`. Of the 41 `.cmake` files under tests/, 6 are phase_labels fixtures (`CTestTestfile.cmake`), 1 is a fixture (`fp_flags_planted.cmake`), 2 are build steps (`mint_resources_data`, `abi_snapshot_update`), and 32 are test scripts run with `cmake -P`.

**Test properties and how many tests use them (Linux static default, approximate where loops depend on found tools):**

| Property | Tests |
|---|---|
| LABELS | every test (phase label on all; topic/flavor labels on nearly all) |
| SKIP_RETURN_CODE 4 | every Catch2 case + 9 soak forms |
| PASS_REGULAR_EXPRESSION | ~70 |
| ENVIRONMENT | every rhi/renderer Catch2 case (cache dir) + ~20 non-Catch2 on Linux (more on M: Metal validation on rhi, renderer, scene and every engine_c GPU host) |
| SKIP_REGULAR_EXPRESSION | ~45 (≈30 stubs, 9 no-network, 2 cross-syntax, 4 build-plan) |
| TIMEOUT | ~60 engine_library tests (20 per flavor); on W every windows_* Catch2 case |
| RESOURCE_LOCK | `display`: every window-tagged case of foundation_tests and rhi_tests (×3 flavors) on L; + windows/macos window exes and engine_c W scene/win32; `build_tree`: 2 on W, 4 on M |
| WILL_FAIL | 10 (6 planted backend lists, dup_singletons_planted, owner_wrong_free_planted ×2, plus the W/M copies of debug_backend_lists_planted) |
| FAIL_REGULAR_EXPRESSION | 2 on L (+1 on M) |
| WORKING_DIRECTORY | never set; default binary dir for all |
| RUN_SERIAL, FIXTURES_*, DEPENDS, DISCOVERY_TIMEOUT, COST, PROCESSORS | 0 |

**Rows marked NONE or handled wrongly/partially:** A4, A6, A11, A14, B2, B4, B5/B6/B17 (platform by file name), B14, B21/B22 (per-flavor tag exclusion), B29, B31, B35, B39, B42, C1, C3, C5, C6, C7, C8, C9, C11, C12, C13 (count), C14 (/MT), C21, D1, D2, D5, D6, D7, D8, E14, E21, E24, E25, E29, E30, E31, E33, E34/E36/E39 (stubs), F1, F3, F4, F5, F12.

---

## CMake inventory: tools/, game/, shaders/, third_party/, and the test-side `.cmake` scripts

Read-only survey of the tree at commit d52fa8c7 (2026-11-29). "Day" is the Phase 29 day whose day file replaces the row; "(generic)"
means only a catch-all line of that day covers it ("any other custom command of the inventory", "the remaining tests/**/*.cmake",
"any gate the inventory found"); **NONE** means no day file's wording covers it. Line numbers are of the file named.

Platforms: L = Linux, W = Windows, M = macOS. "all" = L W M.

### A. Vendored libraries (third_party/, 13 libraries; 16 CMakeLists.txt)

Added by the root `CMakeLists.txt:250-262` (catch2, freetype, sqlite, zlib, libpng, libogg, libvorbis, luajit, stb_image, yyjson; before the
engine's warning options, so they keep their own flags), `:396`/`:502` (libbacktrace, M and L) and `cmake/EngineSentry.cmake` (sentry,
`engine_add_sentry`, called at `CMakeLists.txt:277` W, `:399` M, `:508` L). None is unity-built (each sets `UNITY_BUILD OFF`, and
`CMAKE_UNITY_BUILD` is set only after them, `CMakeLists.txt:514-516`).

| # | What | Where (file:line) | Platforms | Day |
|---|---|---|---|---|
| A1 | **catch2**: `Catch2` static lib from the full `src/catch2` source list (`ALL_FILES`), C++14 minimum (gets C++20 from the root's `CMAKE_CXX_STANDARD 20`) | third_party/catch2/src/CMakeLists.txt:356,373 | all | 516 |
| A2 | catch2: `Catch2WithMain` (only `internal/catch_main.cpp`), `OUTPUT_NAME Catch2Main`; both libraries get `DEBUG_POSTFIX d` (files are `libCatch2d.a`, `libCatch2Maind.a` in the Debug trees) | third_party/catch2/src/CMakeLists.txt:388-402 | all | 516 |
| A3 | catch2: **generated header** `generated-includes/catch2/catch_user_config.hpp` by `configure_file` from `catch_user_config.hpp.in` (`#cmakedefine` per `CATCH_CONFIG_*` option; all options left at their OFF defaults, `CATCH_CONFIG_DEFAULT_REPORTER "console"`, `CATCH_CONFIG_CONSOLE_WIDTH 80`, `CATCH_CONFIG_SHARED_LIBRARY` empty) | third_party/catch2/src/CMakeLists.txt:375; CMake/CatchConfigOptions.cmake:18-84 | all | 516 |
| A4 | catch2: **configure check** `check_cxx_compiler_flag(-ffile-prefix-map=<catch2>/=)` (`add_build_reproducibility_settings`, `CATCH_ENABLE_REPRODUCIBLE_BUILD` ON by default), flag added to both libs on GCC/Clang | third_party/catch2/CMake/CatchMiscFunctions.cmake:10-16,116-121; CMakeLists.txt:16 | L M (GCC/Clang) | 516 |
| A5 | catch2: the root adds `ENGINE_EXCEPTIONS_COMPILE_OPTIONS` PUBLIC to `Catch2` (exceptions on for every test executable that links it); built once, uninstrumented, linked into every flavor | CMakeLists.txt:263-266 | all | 516 |
| A6 | catch2: `project(Catch2 VERSION 3.15.3)`, `GNUInstallDirs`, package-config/pkg-config install rules (inactive: not the main project), `CATCH_DEVELOPMENT_BUILD` OFF so no tests/examples/warnings | third_party/catch2/CMakeLists.txt:13-28,37,124-230 | all | 516 (dropped) |
| A7 | catch2: `extras/Catch.cmake` + `extras/CatchAddTests.cmake`: `catch_discover_tests` (runs each test exe with `--list-tests` at build time, writes ctest files), carrying the engine patch (`PHASE_MAP`/`PHASE_ROOT` phase labels, multi-value `LABELS`/`ENVIRONMENT`) | third_party/catch2/extras/Catch.cmake, CatchAddTests.cmake; VENDORED.md | all | 519 |
| A8 | **freetype**: static C lib, 20 sources (base modules + sfnt, truetype, cff, psaux, pshinter, psnames, smooth, autofit), `FT2_BUILD_LIBRARY`, PUBLIC `FT_CONFIG_OPTIONS_H="engine_ftoption.h"`, include `include/` + `engine_config/`, `C_STANDARD 99`, PIC, `-w` / `/W0`; one build, no sanitizer flavors | third_party/freetype/CMakeLists.txt:1-39 | all | 516 |
| A9 | freetype: `engine_config/engine_ftoption.h` (committed, not generated) `#undef FT_CONFIG_OPTION_USE_ZLIB`/`SYSTEM_ZLIB`; PNG is not enabled and FreeType links neither zlib nor libpng. **Day 516 says "zlib and libpng enabled as today": wrong, both are off today** | third_party/freetype/engine_config/engine_ftoption.h:8-9 | all | 516 (fix the day file) |
| A10 | **sqlite**: `sqlite3` static from `sqlite3.c`; PUBLIC defines `SQLITE_OS_OTHER=1 SQLITE_THREADSAFE=2 SQLITE_OMIT_DESERIALIZE SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_DEPRECATED SQLITE_OMIT_SHARED_CACHE SQLITE_DQS=0 SQLITE_DEFAULT_FOREIGN_KEYS=1 SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_TEMP_STORE=3`; PIC; `-w`/`/w`; one build | third_party/sqlite/CMakeLists.txt | all | 516 |
| A11 | **zlib**: `zlib` from 8 sources; `Z_SOLO=1`, `Z_HAVE_UNISTD_H=1` (not on cl); PIC; `-w`/`/w`; plus **`zlib_asan`/`zlib_tsan` variants** with `ENGINE_ASAN/TSAN_COMPILE_OPTIONS` when the flavor exists | third_party/zlib/CMakeLists.txt | all | 516 |
| A12 | **libpng**: `png` from 15 sources over `zlib`; `PNG_ARM_NEON_OPT=0 PNG_INTEL_SSE_OPT=0 PNG_MIPS_MSA_OPT=0 PNG_POWERPC_VSX_OPT=0 PNG_LOONGARCH_LSX_OPT=0`; committed `pnglibconf.h`/`pngconf.h`; `png_asan`/`png_tsan` over `zlib_asan/_tsan` | third_party/libpng/CMakeLists.txt | all | 516 |
| A13 | **libogg**: `ogg` from `bitwise.c framing.c`; PIC; `-w`; `ogg_asan`/`ogg_tsan` variants | third_party/libogg/CMakeLists.txt | all | 516 |
| A14 | **libvorbis**: `vorbis` from 20 sources (decode-only set) over `ogg`, links `m` on UNIX; `vorbis_asan` adds `-fno-sanitize=undefined` (not cl); `vorbis_tsan` | third_party/libvorbis/CMakeLists.txt | all | 516 |
| A15 | **stb_image**: `stb_jpeg` from `stb_image_impl.c`; PUBLIC `STBI_ONLY_JPEG STBI_NO_STDIO STBI_NO_SIMD STBI_NO_LINEAR STBI_NO_HDR STBI_MAX_DIMENSIONS=16384`; `-w -fwrapv` (GCC/Clang) or `/w`; asan/tsan variants | third_party/stb_image/CMakeLists.txt | all | 516 |
| A16 | **yyjson**: `yyjson` from `yyjson.c`; PUBLIC `YYJSON_DISABLE_WRITER=1 _INCR_READER=1 _FILE=1 _UTILS=1 _NON_STANDARD=1 YYJSON_READER_DEPTH_LIMIT=128`; asan/tsan variants | third_party/yyjson/CMakeLists.txt | all | 516 |
| A17 | **nlohmann_json**: no CMakeLists; header-only, reached by `target_include_directories(shader_mint_lib SYSTEM PRIVATE third_party/nlohmann_json)` | tools/shader_mint/CMakeLists.txt:20 | all | 516 |
| A18 | Six libraries (A11-A16) have per-flavor sanitizer builds; freetype, sqlite3, Catch2, backtrace, sentry, breakpad_client, unwind and luajit are built once, uninstrumented. **Day 516 does not mention the sanitizer variants** | as above | all | 516 (not named) |
| A19 | **libbacktrace**: per-platform file set (`elf.c` L, `macho.c` M; FATAL on W), 11 common sources; `_GNU_SOURCE HAVE_CONFIG_H`; `C_STANDARD 99`; PIC; one build | third_party/libbacktrace/CMakeLists.txt:1-104 | L M | 517 |
| A20 | libbacktrace **configure checks**: `check_include_file` link.h, sys/link.h, mach-o/dyld.h; `check_symbol_exists` dl_iterate_phdr, readlink, lstat, fcntl, strnlen, getpagesize; `check_c_source_compiles` `_Unwind_GetIPInfo`, `__atomic_*`, `__sync_*`; `CMAKE_SIZEOF_VOID_P` → `BACKTRACE_ELF_SIZE`; FATAL if dl_iterate_phdr/GetIPInfo (L) or dyld.h/GetIPInfo (M) missing | third_party/libbacktrace/CMakeLists.txt (check block) | L M | 517 |
| A21 | libbacktrace **generated headers**: `configure_file(config.h.in → generated/config.h)` and `backtrace-supported.h.in → generated/backtrace-supported.h` (`BACKTRACE_SUPPORTED 1, USES_MALLOC 0, SUPPORTS_THREADS 1, SUPPORTS_DATA 1 on L / 0 on M`) | third_party/libbacktrace/CMakeLists.txt (configure_file lines) | L M | 517 |
| A22 | **sentry_native** selection fixed by `engine_add_sentry`: `SENTRY_BACKEND=breakpad`, `SENTRY_TRANSPORT=none`, `SENTRY_BUILD_SHARED_LIBS OFF` (static, PUBLIC `SENTRY_BUILD_STATIC`), tests/examples/benchmarks/install OFF; `C11` on L and M (`CMAKE_C_STANDARD 11`), C99 on W (sentry's default); C++ is the root's 20 (sentry sets 17 only when unset) | cmake/EngineSentry.cmake:7-20; third_party/sentry_native/CMakeLists.txt:80-86,104-112,500-502 | all | 517 |
| A23 | sentry defaults that apply: `SENTRY_PIC` ON (`CMAKE_POSITION_INDEPENDENT_CODE ON` in its scope), `SENTRY_LINK_PTHREAD` ON (`find_package(Threads)`), `SENTRY_HANDLER_STACK_SIZE=64`, `SENTRY_CRASH_MEMORY_RESERVE=0`, `SENTRY_BATCHER_BUFFER_COUNT=3`, `SENTRY_SDK_NAME`/`SDK_VERSION` empty (version read from `include/sentry.h` by regex), `SENTRY_EMBED_INFO` OFF (no `sentry_embedded_info.cpp` configure_file), `SENTRY_TRANSPORT_COMPRESSION` OFF, `SENTRY_INTEGRATION_QT/WER` OFF | third_party/sentry_native/CMakeLists.txt:21-51,114-160,290-300,396-441 | all | 517 |
| A24 | sentry **sources**: `sentry_mpack.c` + src/CMakeLists common list; per-OS path/process/symbolizer/random (`*_windows.c` W, `*_unix.c` + `sentry_unix_pageallocator.c` L M), modulefinder (`_windows`/`_apple`/`_linux`), `transports/sentry_transport_none.c`, `backends/sentry_backend_breakpad.cpp` (`SENTRY_BACKEND_BREAKPAD`), unwinder (`_libunwind.c` L `SENTRY_WITH_UNWINDER_LIBUNWIND`, `_libunwind_mac.c` M, `_dbghelp.c` W), thread stackwalk (`_posix` L, `_mach` M, `_windows` W), screenshot (`_windows.c` `SENTRY_SCREENSHOT_WINDOWS` W, `_none.c` L M), `session_replay_none.c`; `vendor/stb_sprintf.c` on L | third_party/sentry_native/src/CMakeLists.txt:1-311; CMakeLists.txt:388,463-468 | all | 517 |
| A25 | sentry **configure checks**: `check_type_size(long)` → `SIZEOF_LONG`; L: `check_symbol_exists(copy_file_range)` → `SENTRY_HAVE_COPY_FILE_RANGE`; L: `sentry_find_atomic_library` (`check_c_source_compiles` 64-bit `__atomic_load_n`, retry with `-latomic`) | third_party/sentry_native/CMakeLists.txt:477-487,670; cmake/utils.cmake (sentry_find_atomic_library) | L (type size all) | 517 |
| A26 | sentry **flags**: non-MSVC `-Wall -Wextra -Wpedantic -Wno-variadic-macros -Wno-multichar` (+`-Wno-gnu-include-next` on Clang), `sentry_mpack.c` `-w`; MSVC `/utf-8` (C and C++), `/W4 /wd5105`, mpack `/W0`; clang-cl `-Werror -Wall` + 16 `-Wno-*`, then the root adds `-Wno-error -w` to `sentry` under clang-cl | third_party/sentry_native/CMakeLists.txt:158-163,559-631; CMakeLists.txt:278-283 | all | 517 |
| A27 | sentry on Windows: `_WIN32_WINNT=0x0A00` from `CMAKE_SYSTEM_VERSION` 10.x; `SENTRY_THREAD_STACK_GUARANTEE_FACTOR=10`; root forces `SENTRY_THREAD_STACK_GUARANTEE_AUTO_INIT OFF`; libs `dbghelp shlwapi version synchronization`; `SENTRY_WITH_UNWINDER_DBGHELP` | third_party/sentry_native/CMakeLists.txt:302-306,442-450,634-652,675-688; CMakeLists.txt:275 | W | 517 |
| A28 | sentry on Linux: libs `dl rt` (+atomic if needed) + Threads; macOS: dsymutil appended to `CMAKE_<lang>_LINK_EXECUTABLE`/`CREATE_SHARED_LIBRARY` in sentry's directory scope (no effect: it builds only static libs); `RelWithDebInfo` `-O2`→`-O3` in its scope (only matters for a RelWithDebInfo tree; the root default is Debug) | third_party/sentry_native/CMakeLists.txt:345-366,666-702 | L M | 517 |
| A29 | **breakpad_client** (sentry external/): static, `CXX_STANDARD 17` (its own), `SENTRY_BACKEND_BREAKPAD`; common + per-OS client sources (Linux common+client; Apple common + mac; Windows common + client with `_UNICODE UNICODE`); include `external/breakpad/src` PRIVATE and `external/` PUBLIC (for `third_party/lss`); M: `-framework CoreFoundation` | third_party/sentry_native/external/CMakeLists.txt:1-199 | all | 517 |
| A30 | breakpad **configure check** (L): `check_function_exists(getcontext)` → `HAVE_GETCONTEXT`, else `enable_language(ASM)` and `breakpad_getcontext.S` | third_party/sentry_native/external/CMakeLists.txt:141-159 | L | 517 |
| A31 | **libunwind** (sentry vendor/, in use on Linux: `SENTRY_WITH_LIBUNWIND`, `SENTRY_LIBUNWIND_SYSTEM` OFF): `unwind` static, `enable_language(ASM)` for `.S` context code, arch from `CMAKE_SYSTEM_PROCESSOR` (x86_64 → `UNW_TARGET_X86_64=1`, `tdep-x86_64`), `HAVE_CONFIG_H _GNU_SOURCE`, C99, PIC, `-w`, links `dl pthread`; `unwind_remote` not built (native backend only) | third_party/sentry_native/vendor/libunwind/CMakeLists.txt:1-311; sentry CMakeLists.txt:728-754 | L | 517 |
| A32 | libunwind **configure checks**: 13 `check_include_file` (asm/ptrace.h, byteswap.h, elf.h, endian.h, execinfo.h, link.h, signal.h, sys/ptrace.h, sys/syscall.h, sys/types.h, sys/stat.h, sys/param.h, sys/procfs.h), 4 `check_function_exists` (dl_iterate_phdr, mincore, pipe2, sigaltstack), `check_struct_has_member(dl_phdr_info.dlpi_subs)`, 14 `check_c_source_compiles` for `PTRACE_*`/`PT_*` constants | third_party/sentry_native/vendor/libunwind/CMakeLists.txt:212-257 | L | 517 |
| A33 | libunwind **generated headers**: `configure_file(cmake/config.h.cmake.in → include/config.h)` and `libunwind-common.h.cmake.in → include/libunwind-common.h` (PUBLIC include dir) | third_party/sentry_native/vendor/libunwind/CMakeLists.txt:260-278 | L | 517 |
| A34 | **luajit**: option `ENGINE_LUAJIT_JIT` (default ON, OFF on macOS arm64); target processor from `CMAKE_OSX_ARCHITECTURES` (M, one arch per tree, FATAL on a list) or `CMAKE_SYSTEM_PROCESSOR`; builds only x64 L/W and x64/arm64 M (else no `luajit` target and the script demo/bench return) | third_party/luajit/CMakeLists.txt:11-39 | all | 518 |
| A35 | luajit **host program** `luajit_minilua` (`host/minilua.c`, `LUAJIT_TARGET=LUAJIT_ARCH_<arch> LJ_ARCH_HASFPU=1 LJ_ABI_SOFTFP=0`, `-O1`/`/O1`, `-w`, `m`; `_CRT_SECURE_NO_DEPRECATE` on W; on M built for the **host** arch via `OSX_ARCHITECTURES ${CMAKE_HOST_SYSTEM_PROCESSOR}`) | third_party/luajit/CMakeLists.txt:65-79 | all | 518 |
| A36 | luajit **custom command** DynASM: minilua `dynasm.lua` with `-D ENDIAN_LE -D P64 -D FFI -D FPU -D HFABI -D VER=` (L/M x64), `-D WIN ...` (W), arm64 `-D DUALNUM -D VER=80`, `+ -D JIT` when JIT on → `gen/host/buildvm_arch.h` from `vm_<arch>.dasc` | third_party/luajit/CMakeLists.txt:81-100 | all | 518 |
| A37 | luajit **custom command** `luajit.h`: minilua `host/genversion.lua luajit_rolling.h luajit_relver.txt → gen/luajit.h` | third_party/luajit/CMakeLists.txt:102-106 | all | 518 |
| A38 | luajit **host program** `luajit_buildvm` (5 host sources + the two generated headers; `LUAJIT_DISABLE_JIT` when JIT off; host arch on M) | third_party/luajit/CMakeLists.txt:108-122 | all | 518 |
| A39 | luajit **custom commands** buildvm: `-m elfasm` (L) / `machasm` (M) → `lj_vm.S`, `-m peobj` (W) → `lj_vm.obj` linked as an external object; `bcdef ffdef libdef recdef` over the 12 `lib_*.c` → `lj_*def.h`; `folddef` over `lj_opt_fold.c`. **No `vmdef.lua` is generated today** (Day 518 lists it) | third_party/luajit/CMakeLists.txt:124-152 | all | 518 |
| A40 | luajit **library**: 61 core sources + `lj_vm`; SYSTEM PUBLIC include `src/` + `gen/`; L/M `-w -O2 -fomit-frame-pointer -U_FORTIFY_SOURCE -fno-stack-protector`, `_FILE_OFFSET_BITS=64 _LARGEFILE_SOURCE LUAJIT_UNWIND_EXTERNAL` + host defs, M x64 `-fno-stack-check`; W `/w /O2 _CRT_SECURE_NO_DEPRECATE`; PUBLIC `LUAJIT_DISABLE_JIT` when JIT off; links `m dl`; `enable_language(ASM)` off W; one build, all flavors link it | third_party/luajit/CMakeLists.txt:40-58,154-187 | all | 518 |
| A41 | luajit on W: strips `/O*`/`/Ob*` from `CMAKE_C_FLAGS_DEBUG`/`_RELWITHDEBINFO` in its directory | third_party/luajit/CMakeLists.txt:49-54 | W | 518 |

### B. tools/: programs, libraries and generated steps

Added per platform at `CMakeLists.txt:334-382` (W), `:427-495` (M), `:552-582` (L).

| # | What | Where (file:line) | Platforms | Day |
|---|---|---|---|---|
| B1 | `asset_mint` executable (13 sources), links asset_import animation audio asset renderer_passes renderer foundation script; `ASSET_MINT_HAVE_LUAJIT=1/0` from `if(TARGET luajit)` | tools/asset_mint/CMakeLists.txt:3-11 | all | 525 (define: 511/521) |
| B2 | ctests `asset_mint_{mint,verify,incremental,bad_source}` run `check_mint.cmake` (see G) | tools/asset_mint/CMakeLists.txt:13-18 | all | NONE (see G33) |
| B3 | `audio_probe` executable; ctest `audio_probe_list` (`list --backend=null`, PASS_REGEX `null`) | tools/audio_probe/CMakeLists.txt | all | 525 / 519 |
| B4 | `crash_extract` executable (4 sources, + `windows/resolve.cpp` on W); links `foundation_io dbghelp` (W), `foundation_io` (M), `foundation` (L); production options; ctest `crash_extract_tool` via `tool_test.cmake` (G34) | tools/crash_extract/CMakeLists.txt:5-25 | all | 525 |
| B5 | `docgen_lib` (12 sources + `windows/child_process_windows.cpp` or `child_process_posix.cpp`) and `docgen_lib_asan` (when `ENGINE_HAVE_ASAN`), `docgen` executable | tools/docgen/CMakeLists.txt:4-41 | all | 525 |
| B6 | docgen **sample command line built from CMake state**: per platform the compiler (`CMAKE_CXX_COMPILER`), `ENGINE_*_COMPILE_OPTIONS` with generator expressions resolved by regex, `ENGINE_WINDOWS_DEFINITIONS`, `/MDd`/`/MD` by config, `/imsvc` or `/external:I` system includes, `-isysroot` from `CMAKE_OSX_SYSROOT` or `xcrun --show-sdk-path` (execute_process), `-mmacosx-version-min`, `-arch`; link list of ~27 `$<TARGET_FILE:...>` libraries, Windows system libs + `CMAKE_CXX_STANDARD_LIBRARIES` + `ENGINE_CLANG_BUILTINS` + `/LIBPATH`, macOS frameworks, Linux `pkg_check_modules(wayland-client xkbcommon x11)`; `DOCS_FONT_FILE` define; `--prelude docs/samples-prelude.h --build-dir <build>/docs-samples --jobs 4` | tools/docgen/CMakeLists.txt:43-180 | all | 525 |
| B7 | ctests `docs_check docs_links docs_samples docs_lint` (label docs, TIMEOUT 300) | tools/docgen/CMakeLists.txt:182-187 | all | 525 |
| B8 | custom target `docs`: `docgen reference/check/links/samples/lint`, DEPENDS docgen + 20 libs + `asset` | tools/docgen/CMakeLists.txt:189-199 | all | 525 |
| B9 | `metal_mint` executable (`macos/metal_mint.mm`, `-framework Foundation -framework Metal`); returns off Apple | tools/metal_mint/CMakeLists.txt | M | 525 |
| B10 | `net_probe` executable; ctest `net_probe_resolve` (PASS_REGEX `[::1]:80`, label network) | tools/net_probe/CMakeLists.txt | all | 525 / 519 |
| B11 | `resource_server` executable; ctest `resource_server_usage` (PASS_REGEX `usage: resource_server`) | tools/resource_server/CMakeLists.txt | all | 525 / 519 |
| B12 | `script_api_doc` executable; ctest `docs_script_api` (`--check`, WORKING_DIRECTORY source root, label docs, TIMEOUT 300); custom target `script_api_page` (`--write`) when `docs` exists | tools/script_api_doc/CMakeLists.txt | all | 525 |
| B13 | `shader_mint_lib` (3 sources + `windows/run_process_windows.cpp` or `run_process_posix.cpp`; **`ENGINE_EXCEPTIONS_COMPILE_OPTIONS`**, not production; nlohmann SYSTEM include; PUBLIC `renderer_reflection`) and `shader_mint` executable (exceptions too) | tools/shader_mint/CMakeLists.txt | all | 525 |
| B14 | `tools/unicode_data_gen`: Python scripts run by hand; **no CMake at all** (Day 525 lists it "on demand") | tools/unicode_data_gen/README.md | all | (no CMake) |

### C. tools/: the gates (CMake registration + check.cmake script)

Every gate: `cmake -DROOT=<tree> [-DALLOWLIST=...] -P check.cmake`, registered from its `CMakeLists.txt` as the real-tree test plus
planted/clean/stale/no-reason fixture tests (WILL_FAIL or PASS_REGULAR_EXPRESSION). Added on every platform: the 14-gate `foreach` at
`CMakeLists.txt:367-370` (W) and `:480-483` (M), and one line each at `:556-577` (L); the others one line each per platform.

| # | Gate (ctest names) | Where (file:line) | Reads CMake state? | Platforms | Day |
|---|---|---|---|---|---|
| C1 | `abi_check` + `abi_check_library{,_asan,_tsan}` (nm `-D` / `-gU` macho / dumpbin, skipped when not `ENGINE_BUILD_SHARED`) + `abi_check_<case>` / `_exits` | tools/abi_check/CMakeLists.txt:1-90; check.cmake (304) | registration uses `ENGINE_BUILD_SHARED`, `CMAKE_NM`, `ENGINE_MSVC_BIN`, `ENGINE_WINDOWS_INCLUDE_DIRS`, a C compiler for the C header check; script no | all | 527 |
| C2 | `asset_boundary_check` (+5 fixtures) | tools/asset_boundary_check/CMakeLists.txt; check.cmake (189) | **yes: scans `CMakeLists.txt` under engine/ for links to asset_import/ogg/vorbis** | all | 527 |
| C3 | `cmdline_access_check` (+5) | tools/cmdline_access_check/ | no | all | 526 |
| C4 | `config_access_check` (+6) | tools/config_access_check/ | no | all | 526 |
| C5 | `container_use_check` (+4) | tools/container_use_check/ | no | all | 526 |
| C6 | `database_sql_check` (+6) | tools/database_sql_check/ | no | all | 527 |
| C7 | `docs_phase_check` (+3), label docs_phase | tools/docs_phase_check/ | no | all | 527 |
| C8 | `file_access_check` (+6) | tools/file_access_check/ | no | all | 526 |
| C9 | `json_boundary_check` (+6) | tools/json_boundary_check/; check.cmake:57,79 | **yes: globs `CMakeLists.txt` for the yyjson target** | all | 527 |
| C10 | `luajit_boundary_check` (+6) | tools/luajit_boundary_check/; check.cmake:57,79 | **yes: `CMakeLists.txt` links of luajit** | all | 527 |
| C11 | `module_deps_check` (`MIN_EDGES=100`) + 14 fixture tests + `_no_layer`, `_fails` | tools/module_deps_check/CMakeLists.txt:1-48; check.cmake (656) | **yes: `target_link_libraries` in every `CMakeLists.txt` (rule 5), `target` lines of modules.txt** | all | 508 (not in 526/527) |
| C12 | `net_access_check` (+6) | tools/net_access_check/ | no | all | 526 |
| C13 | `platform_neutral_check` (+5 incl. `_raw_defines`, `_comment_prefix`), `-DBOUNDARY` | tools/platform_neutral_check/ | no | all | 526 |
| C14 | `raw_new_check` (+3) | tools/raw_new_check/ | no | all | 526 |
| C15 | `rhi_boundary_check` (+5) | tools/rhi_boundary_check/ | no | all | 526 |
| C16 | `settings_fixtures` (+3: `_clean`, `_planted`, `_planted_message`); note the ctest name is `settings_fixtures`, not `..._check` | tools/settings_fixtures_check/ | no | all | 527 |
| C17 | `shared_state_check` (+5) | tools/shared_state_check/ | no | all | 526 |
| C18 | `shared_unit_check` (+7 incl. `_debt`, `_alias_missing` from a units file written into the build tree) | tools/shared_unit_check/CMakeLists.txt:29 | no (registration writes `units_missing_alias.txt` at configure time) | all | 526 |
| C19 | `signal_safety_check` (+3) | tools/signal_safety_check/ | no | all | 527 |
| C20 | `sqlite_boundary_check` (+6) | tools/sqlite_boundary_check/; check.cmake:57,79 | **yes: `CMakeLists.txt` links of sqlite3** | all | 527 |
| C21 | `std_usage_check` (+7) | tools/std_usage_check/ | no | all | 526 |
| C22 | `ui_widget_style_check` (+3) | tools/ui_widget_style_check/ | no | all | 527 |

### D. tools/: fixture CMakeLists.txt files (planted data, not built)

| # | What | Where | Platforms | Day |
|---|---|---|---|---|
| D1 | 41 fixture `CMakeLists.txt` under module_deps_check (the `link`, `syslib`, `unmapped` cases read `target_link_libraries` from them) | tools/module_deps_check/fixtures/*/{engine,game}/**/CMakeLists.txt | all | 508 (not named) |
| D2 | 8 fixture `CMakeLists.txt` of the boundary gates (bad/good link lines) | tools/{asset,json,luajit,sqlite}_boundary_check/fixtures/**/CMakeLists.txt | all | 527 (not named) |

### E. game/ (22 CMakeLists.txt)

| # | What | Where (file:line) | Platforms | Day |
|---|---|---|---|---|
| E1 | 19 executables: asset_demo, audio_bench, container_bench, ecs_bench, hello_window (+`hello_window_asan` with `engine_asan_runtime` when `platform_asan` exists), input_probe, model_viewer, net_demo, physics_bench, physics_demo, render_features_bench, render_features_demo, renderer_bench, renderer_demo, renderer_demo_mint, rhi_bench, rhi_demo, script_bench, script_demo, spatial_demo, storage_demo, ui_demo; most call `engine_split_debug_info` | game/*/CMakeLists.txt | all | 525 |
| E2 | Game-local static libraries shared across directories: `renderer_demo_lib` (used by renderer_demo, renderer_demo_mint, renderer_bench, ui_demo_lib), `physics_demo_lib`, `render_features_lib` (also render_features_bench), `model_viewer_lib`, `ui_demo_lib`; sources from `../common/` (`settings_main.cpp`, `textures.cpp`, `cube_scene.cpp`) compiled into several programs | game/renderer_demo/CMakeLists.txt:3; game/*/CMakeLists.txt | all | 525 (the scan's "program per directory" rule must cover them) |
| E3 | Path defines: `RENDERER_DEMO_ASSET_DIR`, `RHI_DEMO_ASSET_DIR`, `*_FONT_FILE` (model_viewer, physics_demo, render_features_demo, renderer_demo, renderer_bench, ui_demo, script_demo), `SCRIPT_DEMO_MINTED_DIR`/`DEV_DIR`; `ASSET_DEMO_MODEL` (a test argument) | game/*/CMakeLists.txt | all | 521 |
| E4 | script_demo **configure-time generated source**: `file(READ scripts/demo.lua)` + `configure_file(demo_script.cpp.in → <bin>/demo_script.cpp @ONLY)` with `CMAKE_CONFIGURE_DEPENDS` on demo.lua. **Not named in Day 525** (it names only the minting step) | game/script_demo/CMakeLists.txt:10-12 | all | 525 (generic) |
| E5 | script_demo **custom command** `asset_mint mint-script scripts/demo.script.src → minted/demo.blob` + `dev/5c27de0000000475.lua`; target `script_demo_minted`; empty under `ENGINE_COMPILE_ONLY` | game/script_demo/CMakeLists.txt:15-28 | all | 525 |
| E6 | `if(NOT TARGET luajit) return()` in script_demo and script_bench | game/script_demo:6, game/script_bench:4 | all | 525 / 518 |
| E7 | Tests registered only for `CMAKE_BUILD_TYPE` Release/RelWithDebInfo: `audio_bench_large`, `physics_bench_large`, `render_features_bench_check`, `script_bench_check`, `script_stress_large` (+ soak labels). **No day names build-type-dependent test registration** | game/{audio,physics,render_features,script}_bench/CMakeLists.txt | all | NONE |
| E8 | Settings CLI tests per demo (`<demo>_settings_{list,help,set_every_type,environment,old_flags,legacy_flag_yields,flag_beats_user_file,bad_key,bad_value,save_reproduce}`) through `settings_cli_check.cmake` | game/CMakeLists.txt:1-31 | all | 519 / G2 |
| E9 | Demo test profile: `DEMO_PROFILE_ENV` (APPDATA/LOCALAPPDATA W; HOME + `MTL_DEBUG_LAYER=1;MTL_DEBUG_LAYER_ERROR_MODE=assert;MTL_SHADER_VALIDATION=1` M; XDG_CONFIG_HOME/XDG_STATE_HOME L) and `file(MAKE_DIRECTORY)` of it in `test-tmp/profile` at configure time; per-test `ENGINE_RHI_CACHE_DIR` | game/CMakeLists.txt:34-48 | all | 519 |
| E10 | `<demo>_readme_current` for rhi_demo, renderer_demo, ui_demo (labels demo;docs) via `readme_current.cmake` | game/CMakeLists.txt:70-79 | all | NONE (G1) |
| E11 | GPU/window/demo tests through `expect_run.cmake` (EXPECT_CODE, EXPECT_OUT, SKIP_IF_OUT, FORBID_OUT, SKIP_RETURN_CODE 77, labels gpu;demo, display/soak labels per backend wayland/x11/win32/cocoa) in rhi_demo, renderer_demo, ui_demo, model_viewer, physics_demo, render_features_demo, script_demo, input_probe | game/*/CMakeLists.txt | all | 519 / G4 |
| E12 | `renderer_demo_assets_current` (renderer_demo_mint output equals committed `assets/`, deterministic) via `check_assets.cmake` | game/renderer_demo/CMakeLists.txt:163-167 | all | NONE (G3) |
| E13 | `*_no_vulkan` tests only `if(ENGINE_HAVE_VULKAN)` (rhi_demo, renderer_demo, ui_demo) | game/{rhi,renderer,ui}_demo/CMakeLists.txt | L W | 511 / 519 |

### F. shaders/ (1 CMakeLists.txt + 3 scripts)

| # | What | Where (file:line) | Platforms | Day |
|---|---|---|---|---|
| F1 | Shader list `ENGINE_SHADERS` (35 shaders), `file(GLOB CONFIGURE_DEPENDS *_common.slang)` as extra dependencies | shaders/CMakeLists.txt:1-51 | all | 525 |
| F2 | **Program discovery**: `ENGINE_SLANGC` (cache or env) or `find_program(slangc HINTS C:/Tools/slang-2026.18.2/bin ~/tools/slang-2026.18.2/bin)`; `execute_process(slangc -v)` version must match `v?20xx.y[.z]`; `find_program(spirv-val)`; `ENGINE_DXC` (cache/env, file or dir) or `ENGINE_SDK_BIN` with dxcompiler.dll+dxil.dll → `DXIL_DIR`, `find_program(dxc)` + version; `ENGINE_COMPILE_ONLY` disables slangc | shaders/CMakeLists.txt:52-117 | all (DXIL W) | 511 / 525 |
| F3 | **Custom commands** per shader (when slangc found): `slangc` → SPIR-V + reflection JSON, `spirv-val --target-env vulkan1.3`, slangc DXIL (W), slangc Metal + `metal_mint` (M), then `shader_mint` → committed `<name>.spv.inc`, `.refl.inc`, `.dxil.inc`, `.metallib.inc` in the source tree; permuted shaders (`<name>.perm` manifest) go through `shader_mint --permute` → also `.perm.inc`; DEPENDS names.cmake, shader_mint, metal_mint | shaders/CMakeLists.txt:119-223 | all | 525 |
| F4 | Custom target `shaders` | shaders/CMakeLists.txt:224 | all | 525 |
| F5 | ctest `shaders_check` (`check.cmake`, label shaders, SKIP_REGULAR_EXPRESSION `SKIP:`) | shaders/CMakeLists.txt:230-236 | all (slangc) | 528 |
| F6 | ctest `shaders_portability` (`portability.cmake`, `DXC_REQUIRED` on W with DXIL_DIR) | shaders/CMakeLists.txt:237-251 | all (slangc) | NONE (G6) |

### G. Test-side `.cmake` scripts of ours outside cmake/ (54 scripts + 6 fixtures)

"CMake state" = reads CMakeCache, CMakeLists.txt, CTestTestfile/ctest output, runs cmake -S/--build, or a CMake module.

| # | Script | ctest / caller | Purpose (one line) | Reads CMake state? | Platforms | Day |
|---|---|---|---|---|---|---|
| G1 | game/common/readme_current.cmake | `{rhi,renderer,ui}_demo_readme_current` (game/CMakeLists.txt:72) | README's settings block equals the `--help` golden | no | all | **NONE** |
| G2 | game/common/settings_cli_check.cmake | `<demo>_settings_*` (game/CMakeLists.txt:4-31) | runs a demo with `env -i`, a private profile; golden/regex/reproduce modes | no | all | **NONE** |
| G3 | game/renderer_demo/check_assets.cmake | `renderer_demo_assets_current` | committed textures equal `renderer_demo_mint` output, minting twice is identical | no | all | **NONE** |
| G4 | game/rhi_demo/expect_run.cmake | ~60 demo tests (rhi_demo, renderer_demo, ui_demo, model_viewer, physics_demo, render_features_demo, script_demo, input_probe) | runs a command, checks exit code/output, skip and forbid regexes | no | all | **NONE** |
| G5 | shaders/check.cmake | `shaders_check` | re-mints every shader and compares with committed `.spv.inc`/`.refl.inc`/`.dxil.inc`/`.perm.inc` | no (messages name `cmake --build ... --target shaders`) | all | 528 |
| G6 | shaders/portability.cmake | `shaders_portability` | every shader/permutation compiles to HLSL (+dxc) and MSL | no | all | **NONE** |
| G7 | shaders/names.cmake | included by shaders/CMakeLists.txt:48 and check.cmake:11 (functions, not a test) | symbol/stage names and slangc argument lists per shader | is CMake code | all | **NONE** |
| G8 | tests/audio/check_audio_backend_lists.cmake | `audio_backend_lists`, `_planted` | `Backend:` functions of engine/audio match engine/audio/BACKEND.md | no | all | 528 |
| G9 | tests/debug/check_backend_lists.cmake | `debug_backend_lists` (+`_clean`, `_planted`, `_planted_count`) | debug `Backend:` functions in both BACKEND.md files | no | all | 528 |
| G10 | tests/debug/check_no_network.cmake | `debug_no_network_<binary>`, `debug_no_network_check_{clean,planted,imports_planted,defines_clean}` | readelf: no network/TLS library or import | no | L | 528 |
| G11 | tests/debug/check_no_network_macos.cmake | `debug_no_network_<binary>`, `debug_no_network_check_macos_*` | otool -L / nm -u form | no | M | 528 |
| G12 | tests/debug/check_no_network_windows.cmake | `debug_no_network_<binary>`, `debug_no_network_check_windows_*` | link /dump or llvm-readobj import form | no | W | 528 |
| G13 | tests/debug/cross_syntax/check_cross_syntax.cmake | `debug_cross_syntax_{windows,macos}` | clang -fsyntax-only of neutral debug headers for another triple (skips without clang++) | no | all (clang++) | 529 (generic) |
| G14 | tests/engine_library/abi_snapshot_check.cmake | `engine_abi_snapshot` | generator output equals `abi/engine_api.snapshot` or is an append under a higher minor | no | L M W | 528 |
| G15 | tests/engine_library/abi_snapshot_update.cmake | custom target `engine_abi_snapshot_update` (not a test) | rewrites the snapshot | no | L M W | 528 |
| G16 | tests/engine_library/check_option.cmake | `engine_shared_option` | **`ENGINE_BUILD_SHARED:BOOL` is in CMakeCache.txt, defaults OFF** | **yes (CMakeCache.txt)** | all | 528 |
| G17 | tests/engine_library/engine_h_coverage.cmake | `engine_h_covers_table` | every function-table member of engine_c.h is called by engine.h | no | all | 528 |
| G18 | tests/engine_library/install_consumer.cmake | `engine_install_consumer` (skipped unless shared) | **`cmake --install`, then `cmake -S consumer -B` + `--build` against the prefix** | **yes (runs CMake, the Engine package)** | L M | 528 / 530 |
| G19 | tests/engine_library/ios_header_check.cmake | `engine_c_header_ios` | engine_c.h compiles freestanding for an iOS target | no (gets `CMAKE_C_COMPILER`) | M | 528 (generic "...") |
| G20 | tests/engine_library/macos/run_cocoa_host.cmake | `engine_c_cocoa*` (WRAP of `engine_library_c_test`) | runs host_cocoa with OBJC_DEBUG_MISSING_POOLS, fails on engine pool misses | no | M | 528 (generic) |
| G21 | tests/engine_library/mint_resources_data.cmake | **custom command** → `resource_data/done.txt`, target `engine_resource_data` (a build step, not a test) | mints the resource host test's blobs with asset_mint | no | L M W | 525/528 (generic) |
| G22 | tests/engine_library/tutorial_doc_check.cmake | `engine_tutorial_loading_matches_doc` | the tutorial's first ```c block equals the program | no | L | 528 (generic) |
| G23 | tests/foundation/check_window_backend_lists.cmake | `window_backend_lists`, `_planted` | engine/platform/ directories match engine/platform/BACKEND.md | no | all | 529 (generic) |
| G24 | tests/io/check_io_backend_lists.cmake | `io_backend_lists`, `_planted` | io `Backend:` functions match io/BACKEND.md | no | all | 529 (generic) |
| G25 | tests/io/cross_syntax/check_io_cross_syntax.cmake | `io_cross_syntax_{windows,macos}` | cross-triple syntax check of io headers | no | all (clang++) | 529 (generic) |
| G26 | tests/net/check_net_backend_lists.cmake | `net_backend_lists`, `_planted` | net `Backend:` functions match net/BACKEND.md | no | all | 529 (generic) |
| G27 | tests/phase_labels/check.cmake | `test_phase_labels`, `_planted_*` fixtures | exactly one phase label per test, flavors per phase, unused map lines | **yes: runs `ctest -N -V` on the build dir** | all | 529 |
| G28 | tests/phase_labels/fixtures/{doubled,extra_flavor,good,missing_flavor,platform_only,unlabeled}/CTestTestfile.cmake (6) | read by G27 through ctest (copied into the build tree, tests/phase_labels/CMakeLists.txt:7) | planted ctest listings | **are CTest files** | all | 529 (not named) |
| G29 | tests/physics/fp_flags_check.cmake | `physics_fp_flags_check` | `engine_fp_check_flags` rejects planted fast-math/FMA flags | **yes: includes cmake/EngineFpCheck.cmake, checks `CMAKE_*_FLAGS*`** | all | 528 |
| G30 | tests/physics/fp_flags_planted.cmake | run by G29 via execute_process | a planted `CMAKE_CXX_FLAGS_RELEASE -ffast-math` must fail | **yes (CMake variables)** | all | 528 |
| G31 | tests/rhi/check_lifecycle_list.cmake | `rhi_lifecycle_lists` | Device/Swapchain lifecycle functions match BACKEND-LIFECYCLE.md | no | all | 529 (generic) |
| G32 | tests/rhi/cross_syntax/check_rhi_cross_syntax.cmake | `rhi_cross_syntax_{windows,macos}` | cross-triple syntax check of RHI headers | no | all (clang++) | 529 (generic) |
| G33 | tools/asset_mint/check_mint.cmake | `asset_mint_{mint,verify,incremental,bad_source}` | runs asset_mint over a copy of tests/asset/mint_sample, checks codes/messages | no | all | **NONE** (Day 527 requires no `.cmake` under tools/ but neither 526 nor 527 ports it) |
| G34 | tools/crash_extract/tool_test.cmake | `crash_extract_tool` | crash_extract on good/no-minidump/truncated/missing envelopes | no | all | **NONE** (same as G33) |
| G35 | tests/rhi/macos/run_autorelease_pools.cmake | `metal_autorelease_pools` | reset loop with OBJC_DEBUG_MISSING_POOLS, counts the test thread's misses | no | M | 529 (generic) |
| G36 | tests/rhi/macos/run_validation_planted.cmake | `metal_validation_planted` | passes only when Metal validation aborted the planted program | no | M | 529 (generic) |
| G37 | tests/settings/check_settings_backend_lists.cmake | `settings_backend_lists`, `_planted` | settings `Backend:` functions match settings/BACKEND.md | no | all | 529 (generic) |
| G38 | tests/settings/cross_syntax/check_settings_cross_syntax.cmake | `settings_cross_syntax_{windows,macos}` | cross-triple syntax check of settings headers | no | all (clang++) | 529 (generic) |
| G39 | tests/test_phase_script/base.cmake | `test_phase_script_base` | the base `--affected` picks, in a scratch git repo | no | all | 529 (generic) |
| G40 | tests/test_phase_script/check.cmake | `test_phase_script_<case>` (~40), `_bad_side_phases` | `test-phase.sh --dry-run` phases and "X of Y" equal `ctest -N` selection | **yes: `ctest -N` counts** | all | 529 |
| G41 | tests/test_phase_script/flavor_targets.cmake | `test_phase_script_flavor_targets`, `_planted` | each test's programs are built by its flavor's `engine_tests_<flavor>` target | **yes: `ctest -N -V` + `engine_flavor_targets.txt` (cmake/EngineFlavorTargets.cmake)** | all | 529 (generic) |
| G42 | tests/test_phase_script/module_map_paths.cmake | `test_phase_script_module_map_paths` | every path of tests/module_map.txt exists; source dirs have a line (exempts `CMakeLists.txt`-only dirs) | **yes: treats CMakeLists.txt specially** | all | 529 (generic) |
| G43 | tests/test_phase_script/partition.cmake | `test_phase_script_flavors_partition_<phase>` | plain+asan+tsan selections add up to the all-flavor selection | indirectly (through test-phase.sh/ctest) | all | 529 (generic) |
| G44 | tests/types/cross_syntax/check_types_cross_syntax.cmake | `types_cross_syntax_{windows,macos}` | cross-triple syntax check of the type headers | no | all (clang++) | 529 (generic) |
| G45 | tests/windows/discovery/check.cmake | `windows_toolchain_discovery_<tc>` | **configures, builds and runs tests/windows/discovery with a toolchain file and Ninja from a stripped environment** | **yes (cmake -S/-B -G Ninja, toolchain files)** | W | 529 |
| G46 | tools/*/check.cmake (22 gates) | section C | see C | C2, C9, C10, C11, C20 yes | all | 508 / 526 / 527 |
| G47 | third_party/sentry_native/cmake/utils.cmake | included by sentry (A25) | version resource, atomic-library check | CMake module | all | 517 |

Not in this scope but seen: `tests/windows/discovery/CMakeLists.txt` (the scratch project G45 builds; Day 529/536), and the `cmake/` modules
(`EngineFpCheck.cmake` is the one a test includes).

### Row counts

A 41, B 14, C 22, D 2, E 13, F 6, G 47 (G covers 54 script files + 6 CTestTestfile fixtures; G46 groups the 22 gate scripts, which are also
C1-C22).

### Gates and scripts the day files do not name

- Gates: none missing from Days 526-527 except `module_deps_check`, which Day 508 owns (its 41 fixture CMakeLists.txt, D1, and the boundary
  gates' 8, D2, are not named anywhere). Note the ctest is `settings_fixtures`, not `settings_fixtures_check`.
- tools/ non-gate scripts: `tools/asset_mint/check_mint.cmake`, `tools/crash_extract/tool_test.cmake` (Day 527's "no `.cmake` under tools/"
  check would fail on them).
- game/ scripts (outside Day 529's `tests/**`): `game/common/readme_current.cmake`, `game/common/settings_cli_check.cmake`,
  `game/renderer_demo/check_assets.cmake`, `game/rhi_demo/expect_run.cmake` (the last runs about 60 demo tests).
- shaders/: `portability.cmake` (`shaders_portability`) and `names.cmake` (the shader name/argument functions the build and check share).
- tests/ scripts covered only by "the remaining": the five `cross_syntax` scripts, four `*_backend_lists` (foundation, io, net, settings),
  `check_lifecycle_list`, both `tests/rhi/macos/run_*`, `run_cocoa_host`, `ios_header_check`, `tutorial_doc_check`, `mint_resources_data` (a
  build step), `test_phase_script/{base,flavor_targets,module_map_paths,partition}`, the six `CTestTestfile.cmake` fixtures.

### Day-file inaccuracies found

- Day 516: FreeType does **not** have zlib or libpng enabled today (`engine_ftoption.h` undefines zlib; PNG off; no link).
- Day 516: the six sanitizer-flavored vendored libraries (zlib, png, ogg, vorbis with `-fno-sanitize=undefined` on asan, stb_jpeg, yyjson) are
  not mentioned; Catch2's `DEBUG_POSTFIX d` and its `-ffile-prefix-map` flag check are not either.
- Day 517: libunwind **is** in use (Linux, vendored, ~32 configure checks, 2 generated headers, ASM); breakpad's `getcontext` check;
  sentry's `copy_file_range`, `SIZEOF_LONG` and atomic checks; the root's clang-cl `-Wno-error -w` and `THREAD_STACK_GUARANTEE_AUTO_INIT OFF`.
- Day 518: `vmdef.lua` is not generated by today's build; `luajit.h` (genversion.lua) is, and the macOS host tools are built for the host arch.
- Day 525: the script demo's configure-time `demo_script.cpp` (embedding `demo.lua`) is not named; `unicode_data_gen` has no CMake.
- No day handles tests registered only in Release/RelWithDebInfo trees (E7).

---

## Resolutions (Day 506)

Every row marked NONE, WRONG or PARTIAL above, with the day file that now owns it (numbers as of 2026-11-30, after `os::Process` moved to Day 510 and the configurations and probes to Days 511 and 512). Design changes these caused
are in the spec's section "Changes from the inventory".

| Rows | Resolution | Day |
|---|---|---|
| engine #9, #10 | `ENGINE_BUILD_CONFIG`, `ENGINE_CRASH_HANDLER_DEFAULT` set by the build type | 511 |
| engine #5 | `--build-type debug/release/relwithdebinfo/minsizerel` | 511 |
| engine #33, #34 | MSVC and SDK directories as `/external:I`, `/imsvc`, `/LIBPATH:` flags, never the environment; the Developer Command Prompt check | 507, 511, 533 |
| engine #12 | split debug info is `-g` plus `scripts/split-debug.sh`, not `-gsplit-dwarf` | 514 |
| engine #36, #48, #51, #53, tests C3 | `clang_rt.builtins`, `engine.manifest` with `mt.exe`, `--build-id`, same-name sources refused on macOS, module libraries | 514, 533 |
| engine #48 (deletion) | `engine.manifest` is kept and moved, not deleted with `cmake/` | 538 |
| engine #49 | console subsystem always; the source pragma picks GUI | 509, 526, 533 |
| engine #55, #25, #26 | no ASan for clang-cl; `ENGINE_VULKAN_SDK` and the overrides kept | 511 |
| engine #57, tests C21 | ASan DLLs copied beside asan executables on Windows | 533 |
| engine #59, tests A14 | per-flavor build targets, `engine_flavor_targets.txt` | 514, 521 |
| engine #60, tools A | which vendored libraries have asan/tsan copies | 516 |
| engine #61, #69, #70 | link exactly what CMake links; the 16 Windows libraries; the filtered Vulkan headers | 512, 533 |
| engine #84 | platform-only files outside platform directories: moved, renamed, or `<platform>_sources` keys | 509 |
| engine #85, #88 | the map gains modules where CMake splits one (`platform_input`, `renderer_reflection`, ...) | 508 |
| engine #113, #114 | the host package keeps `find_package(Engine)`, `engine::engine`, `engine.pc` | 531 |
| engine #121 | death-test child added by the scan | 509 |
| engine #3 | `.m` files | 509 |
| engine #24 | test-tmp directories made by the runner | 519 |
| engine #79 | a directory left out on one platform: the `platforms` key | 509 |
| tests A4, E13 | soak forms: the `soak_form` marker | 520 |
| tests A11 | discovery re-labels when `tests/phases.txt` changes | 519 |
| tests B2, B10, B17, B18, D1, D2 | several executables per directory, sources and include directories from outside the test directory | 509 |
| tests B14, C1, C5, D8 | `fp_contract_probe`, `tsan_canary`, the stripped copy, configure-time file operations | 520 |
| tests B43, F12 | tag exclusion per flavor; variant suffixes | 519 |
| tests C7-C9, C12 | compile-fail and expected-failure builds at test time | 520 |
| tests C11 | header self-containment translation units | 520 |
| tests D5, D6, B29 | program paths, per-flavor values and `DOCGEN_CXX` in `build_paths.h` and `[flavor]` sections | 522 |
| tests D7 | program probes: bash, git, strip, nawk, readobj/dumpbin | 512 |
| tests E30 | build-plan tests assert `vsebuild build` | 521, 530 |
| tests E36, E39 | skipped stubs keep the test list the same | 520 |
| tests F1-F5 | labels and the pass, fail and skip patterns | 519, 520 |
| tests, the remaining non-Catch2 tests | `test:` lines with `run:`, `[test]` sections | 520 |
| tests (`engine_shared_option`) | reads the choices file, not `CMakeCache.txt` | 530 |
| tools A (FreeType) | zlib and libpng are off today | 516 |
| tools A (sentry) | libunwind on Linux, its configure checks, Breakpad's and sentry's checks | 517 |
| tools A (LuaJIT) | `luajit.h` generated, `vmdef.lua` not | 518 |
| tools D | the gates' fixture `CMakeLists.txt` files | 528, 538 |
| tools E7, G (script demo) | Release-only tests, `demo_script.cpp`, `mint_resources_data` | 526 |
| tools G1-G4 | the scripts under `game/`, `expect_run.cmake` (about 60 tests) | 530 |
| tools G6, G7 | `shaders/portability.cmake`, `shaders/names.cmake` | 529 |
| tools G33, G34 | `tools/asset_mint/check_mint.cmake`, `tools/crash_extract/tool_test.cmake` | 528 |
| tools C (`settings_fixtures`) | the ctest's name | 528 |
