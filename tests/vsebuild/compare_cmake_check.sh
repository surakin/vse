#!/usr/bin/env bash
# The layers vsebuild builds so far, compared command by command with the CMake build tree this test runs in: a vsebuild
# tree is configured like it (the same compiler family and unity mode), and `vsebuild compare-cmake` must find no
# difference that tools/vsebuild/cmake_differences.txt does not list, and no stale entry there.
#
#   tests/vsebuild/compare_cmake_check.sh <source root> <cmake build dir> <vsebuild> <work directory>
#
# Exit 77 (skipped) for a tree the comparison does not cover yet: not a Ninja tree, or the shared-library build.
# Each layer's day adds its targets to the lists below.
set -euo pipefail
[ $# -eq 4 ] || { echo "usage: compare_cmake_check.sh <source root> <cmake build dir> <vsebuild> <work directory>" >&2; exit 64; }
root=$1 cmake_dir=$2 tool=$3 work=$4
cache="$cmake_dir/CMakeCache.txt"
[ -f "$cmake_dir/build.ninja" ] || { echo "compare_cmake_check: $cmake_dir is not a Ninja tree: skipped"; exit 77; }
value() { sed -n "s/^$1:[A-Z]*=//p" "$cache" | head -n 1; }
shared=0
[ "$(value ENGINE_BUILD_SHARED)" = "ON" ] && shared=1
# The compiler family from CMake's own identification (the compiler's file name may be `c++` for either).
# (from the directory of the CMake version that configured the tree, not one an older CMake left)
version="$(value CMAKE_CACHE_MAJOR_VERSION).$(value CMAKE_CACHE_MINOR_VERSION).$(value CMAKE_CACHE_PATCH_VERSION)"
id=$(sed -n 's/^set(CMAKE_CXX_COMPILER_ID "\(.*\)")$/\1/p' "$cmake_dir/CMakeFiles/$version/CMakeCXXCompiler.cmake")
case "$id" in
  GNU) compiler=gcc ;;
  Clang) compiler=clang ;;
  *) echo "compare_cmake_check: the CMake tree's compiler '$id' is not compared yet: skipped"; exit 77 ;;
esac
unity=on
[ "$(value ENGINE_UNITY_BUILD)" = "OFF" ] && unity=off
# The configuration: the `linux-nojit` preset leaves LuaJIT's JIT out.
config=linux
[ "$(value ENGINE_LUAJIT_JIT)" = "OFF" ] && config=linux-nojit

# The layers below debug in every flavor, and the tool (plain only in CMake).
ours=() theirs=()
for t in base os mem log math string io os_services debug settings; do
  ours+=("$t" "${t}_asan" "${t}_tsan")
done
for t in foundation_base foundation_io foundation_debug foundation_settings; do
  theirs+=(--cmake-target "$t" --cmake-target "${t}_asan" --cmake-target "${t}_tsan")
done
ours+=(vsebuild)
theirs+=(--cmake-target vsebuild)
# The vendored libraries with plain build files: in every flavor, or built once (plain) for all of them.
for t in zlib png ogg vorbis yyjson stb_jpeg; do
  ours+=("$t" "${t}_asan" "${t}_tsan")
  theirs+=(--cmake-target "$t" --cmake-target "${t}_asan" --cmake-target "${t}_tsan")
done
for t in kwsys_regex sqlite3 freetype Catch2 Catch2WithMain backtrace breakpad_client unwind sentry luajit luajit_minilua luajit_buildvm; do
  ours+=("$t")
  theirs+=(--cmake-target "$t")
done
# The tests of those layers (their links to Catch2 come with its build file). foundation_tests (the file-layer and window
# tests) waits for the platform layer.
for t in cstr_tests foundation_sanitized_tests io_tests lang_tests settings_tests sync_tests types_tests; do
  ours+=("$t" "${t}_asan" "${t}_tsan")
  theirs+=(--cmake-target "$t" --cmake-target "${t}_asan" --cmake-target "${t}_tsan")
done
ours+=(foundation_base_tests types_tests_portable)
theirs+=(--cmake-target foundation_base_tests --cmake-target types_tests_portable)
# The crash layer's tests: the Catch2 tests and the allocation-counting ones in every flavor, the checks-off executable and
# the plugin the stack-trace tests load (plain only).
for t in debug_tests debug_alloc_tests; do
  ours+=("$t" "${t}_asan" "${t}_tsan")
  theirs+=(--cmake-target "$t" --cmake-target "${t}_asan" --cmake-target "${t}_tsan")
done
ours+=(debug_checks_off_tests debug_test_plugin)
theirs+=(--cmake-target debug_checks_off_tests --cmake-target debug_test_plugin)
# The middle layers (jobs, window and input, the RHI with its backends, the renderer, text and the UI) and what their tests link,
# each library in every flavor, and the tests of those layers.
for t in jobs platform rhi rhi_vulkan rhi_backends renderer renderer_passes renderer_reflection text ui ui_window ecs scene asset \
         animation spatial asset_import jobs_tests rhi_tests renderer_tests text_tests ui_tests; do
  ours+=("$t" "${t}_asan" "${t}_tsan")
  theirs+=(--cmake-target "$t" --cmake-target "${t}_asan" --cmake-target "${t}_tsan")
done
# The upper layers: the libraries of storage to scripting, and their tests (the socket executables of net and asset carry the sanitizer
# in a different place of their names in the two builds, so only their test lists are compared, by test_runner_check).
for t in storage database database_sqlite net physics audio script script_physics script_media engine_c animation_tests asset_tests \
         audio_tests audio_physics_tests database_tests ecs_tests net_tests physics_tests scene_tests script_tests script_media_tests \
         script_physics_tests spatial_tests storage_tests; do
  ours+=("$t" "${t}_asan" "${t}_tsan")
  theirs+=(--cmake-target "$t" --cmake-target "${t}_asan" --cmake-target "${t}_tsan")
done
ours+=(model_viewer_tests engine_c_noimport)
theirs+=(--cmake-target model_viewer_tests --cmake-target engine_c_noimport)
ours+=(foundation_tests tsan_canary)
theirs+=(--cmake-target foundation_tests --cmake-target tsan_canary)

rm -rf "$work"
mkdir -p "$work"
if [ "$shared" = 1 ]; then
  # The shared engine library in every flavor (its modules come with it); the intended differences of both files.
  cat "$root/tools/vsebuild/cmake_differences.txt" "$root/tools/vsebuild/cmake_differences_posix.txt" "$root/tools/vsebuild/cmake_differences_linux.txt" "$root/tools/vsebuild/cmake_differences_vulkan.txt" "$root/tools/vsebuild/cmake_differences_shared.txt" >"$work/differences.txt"
  "$tool" configure linux --shared --root "$root" --build-dir "$work/tree" --compiler "$compiler" --unity "$unity" >/dev/null
  "$tool" compare-cmake "$cmake_dir" engine engine_asan engine_tsan --partial --differences "$work/differences.txt" \
    --root "$root" --build-dir "$work/tree" || exit 1
  [ "$(uname)" = Linux ] || { echo "compare_cmake_check: the exports are compared with nm on Linux only: skipped"; exit 77; }
  command -v nm >/dev/null && command -v cmake >/dev/null || { echo "compare_cmake_check: no nm or cmake: skipped"; exit 77; }
  # The library itself: built under vsebuild in every flavor, the same exported symbols as CMake's (nm -D) and the ABI check passes.
  "$tool" build --root "$root" --build-dir "$work/tree" --flavor all engine >"$work/build.log" 2>&1 \
    || { cat "$work/build.log"; echo "compare_cmake_check: the shared library did not build" >&2; exit 1; }
  for suffix in "" _asan _tsan; do
    ours_lib="$work/tree/include/engine/libengine$suffix.so"
    theirs_lib="$cmake_dir/engine/engine_c/libengine$suffix.so"
    diff <(nm -D --defined-only "$ours_lib" | awk '{print $3}' | sort) <(nm -D --defined-only "$theirs_lib" | awk '{print $3}' | sort) \
      || { echo "compare_cmake_check: libengine$suffix.so exports other symbols than CMake's" >&2; exit 1; }
    "$cmake_dir/tools/abi_check/abi_check" --exports "$root/abi/engine.exports" --version-header "$root/include/engine/engine_abi_version.h" \
      --library "$ours_lib" --nm "$(command -v nm)" || exit 1
  done
  exit 0
fi
"$tool" configure "$config" --root "$root" --build-dir "$work/tree" --compiler "$compiler" --unity "$unity" >/dev/null
# The programs and tools: the C hosts of the engine library (the programs of its [test.*] sections), the shader tool and the script demo with
# their tests, the generated-source tool and the minter, each in the flavors its build file gives (what `explain` says).
extra=$(sed -n 's/^program = //p' "$root/tests/engine_library/build.conf" | sed -E 's/_(asan|tsan)$//' | sort -u | grep -vx asset_mint)
for t in asset_mint engine_c_tests engine_c_api_bench_static abi_snapshot_gen module_deps_check $extra shader_mint shader_mint_tests script_demo script_demo_tests embed_text renderer_demo_mint std_usage_check file_access_check config_access_check cmdline_access_check net_access_check raw_new_check container_use_check rhi_boundary_check shared_state_check shared_unit_check platform_neutral_check json_boundary_check sqlite_boundary_check luajit_boundary_check asset_boundary_check database_sql_check docs_phase_check signal_safety_check settings_fixtures_check ui_widget_style_check abi_check asset_mint_check crash_extract_check backend_lists_check no_network_check engine_library_check shaders_check fp_flags_check cross_syntax_check expect_run demo_checks macos_checks phase_labels_check install_consumer gate_support; do
  flavors=$("$tool" explain --root "$root" "$t" 2>&1 | sed -n 's/^  flavors: //p')
  [ -n "$flavors" ] || { echo "compare_cmake_check: the scan has no target '$t' (or it has no flavor)" >&2; exit 1; }
  for f in $flavors; do
    n=$t
    [ "$f" = plain ] || n="${t}_$f"
    ours+=("$n")
    theirs+=(--cmake-target "$n")
  done
done
differences=()
if [ "$config" = linux-nojit ]; then
  cat "$root/tools/vsebuild/cmake_differences.txt" "$root/tools/vsebuild/cmake_differences_posix.txt" "$root/tools/vsebuild/cmake_differences_linux.txt" "$root/tools/vsebuild/cmake_differences_vulkan.txt" "$root/tools/vsebuild/cmake_differences_nojit.txt" >"$work/differences.txt"
  differences=(--differences "$work/differences.txt")
fi
"$tool" compare-cmake "$cmake_dir" "${ours[@]}" --root "$root" --build-dir "$work/tree" "${theirs[@]}" "${differences[@]}"
