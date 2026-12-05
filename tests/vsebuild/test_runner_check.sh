#!/usr/bin/env bash
# The tests vsebuild lists, compared with the tests of the CMake tree this test runs in: for the Catch2 executables vsebuild
# builds so far, in every flavor the tree has, `vsebuild test --list` gives the same names with the same labels as ctest, and
# ctest has no other test of those executables.
#
#   tests/vsebuild/test_runner_check.sh <source root> <cmake build dir> <vsebuild> <work directory>
#
# Exit 77 (skipped) without Python 3 (which reads ctest's JSON listing). Each layer's day adds its executables below.
set -euo pipefail
[ $# -eq 4 ] || { echo "usage: test_runner_check.sh <source root> <cmake build dir> <vsebuild> <work directory>" >&2; exit 64; }
root=$1 cmake_dir=$2 tool=$3 work=$4
command -v python3 >/dev/null || { echo "test_runner_check: python3 is not installed: skipped"; exit 77; }

targets=(cstr_tests foundation_sanitized_tests io_tests lang_tests settings_tests sync_tests types_tests
         foundation_base_tests types_tests_portable debug_tests debug_alloc_tests debug_checks_off_tests
         jobs_tests text_tests ui_tests rhi_tests renderer_tests
         animation_tests asset_tests asset_tests_sockets audio_physics_tests audio_tests database_tests ecs_tests
         model_viewer_tests net_tests physics_tests scene_tests script_media_tests script_physics_tests script_tests
         spatial_tests storage_tests net_tests_sockets script_demo_tests shader_mint_tests engine_c_tests)
# The programs the `[test.*]` sections of tests/engine_library run (built with the tests, not test targets).
programs=(install_consumer phase_labels_check macos_checks demo_checks expect_run shader_mint abi_snapshot_gen fp_flags_check shaders_check engine_library_check cross_syntax_check no_network_check backend_lists_check crash_extract_check asset_mint_check abi_check ui_widget_style_check settings_fixtures_check signal_safety_check docs_phase_check database_sql_check json_boundary_check sqlite_boundary_check luajit_boundary_check asset_boundary_check std_usage_check file_access_check config_access_check cmdline_access_check net_access_check raw_new_check container_use_check rhi_boundary_check shared_state_check shared_unit_check platform_neutral_check docgen script_api_doc tutorial_clear_window audio_sample audio_sample_asan audio_sample_tsan host_acceptance_scene host_acceptance_scene_asan host_audio host_audio_asan host_audio_live host_audio_live_asan host_audio_live_tsan host_audio_streams host_audio_streams_asan host_audio_streams_tsan host_audio_tsan host_audio_world host_audio_world_asan host_audio_world_tsan host_c host_c_asan host_character_world host_character_world_asan host_character_world_tsan host_cpp host_cpp_asan host_cpp_tsan host_c_tsan host_glass_screen host_glass_screen_asan host_glass_screen_tsan host_import host_import_asan host_import_off host_import_tsan host_instances host_instances_asan host_instances_tsan host_offscreen host_offscreen_asan host_physics host_physics_asan host_physics_joints host_physics_joints_asan host_physics_joints_tsan host_physics_tsan host_resources host_resources_asan host_resources_tsan host_runtime host_runtime_asan host_runtime_tsan host_scene host_scene_asan host_script host_script_asan host_script_character host_script_character_asan host_script_character_tsan host_script_instances host_script_instances_asan host_script_instances_tsan host_script_scene host_script_scene_asan host_script_scene_tsan host_script_tsan host_surface host_surface_asan host_terrain host_terrain_asan host_terrain_tsan physics_fuzz physics_fuzz_asan physics_fuzz_tsan physics_sample physics_sample_asan physics_sample_tsan asset_demo input_probe model_viewer net_demo physics_demo render_features_demo renderer_bench rhi_bench rhi_demo spatial_demo storage_demo ui_demo audio_probe net_probe resource_server module_deps_check renderer_demo renderer_demo_mint script_demo no_network_check script_sample script_sample_asan script_sample_tsan walk_around walk_around_asan )

rm -rf "$work"
mkdir -p "$work"
"$tool" configure linux --root "$root" --build-dir "$work/tree" >/dev/null
"$tool" build --root "$root" --build-dir "$work/tree" --flavor all "${targets[@]}" "${programs[@]}" >"$work/build.log" 2>&1 \
  || { cat "$work/build.log"; echo "test_runner_check: the build failed" >&2; exit 1; }
"$tool" test --root "$root" --build-dir "$work/tree" --flavor all --all --no-build --list >"$work/vsebuild.txt"
(cd "$cmake_dir" && ctest --show-only=json-v1) >"$work/ctest.json"

python3 -I - "$work/vsebuild.txt" "$work/ctest.json" "$work" <<'PY'
import json, os, sys
listing, ctest_json, work = sys.argv[1:4]
ours = {}
for line in open(listing, encoding="utf-8"):
    name, _, labels = line.rstrip("\n").partition("\t")
    ours[name] = set(x for x in labels.split(";") if x)
theirs = {}
for t in json.load(open(ctest_json, encoding="utf-8"))["tests"]:
    labels = set()
    for p in t.get("properties", []):
        if p["name"] == "LABELS":
            labels = set(p["value"])
    theirs[t["name"]] = (labels, os.path.basename(t.get("command", [""])[0]))
# ctest's tests of the executables vsebuild covers: the programs of the tests it lists, in every flavor.
programs = set(theirs[n][1] for n in ours if n in theirs)
# `cmake -E env` wraps the command of a few tests (the Vulkan loader hidden): it is not a program of ours.
programs.discard("cmake")
bad = []
# Tests CMake registers only where slangc was found.
optional_in_cmake = {"shaders_check", "shaders_portability"}
for n in sorted(ours):
    if "compile_fail" in ours[n]:
        continue  # CMake checks these at configure time (try_compile), not as tests
    if n not in theirs and n in optional_in_cmake:
        continue
    if n not in theirs:
        bad.append("only in vsebuild: " + n)
    elif ours[n] != theirs[n][0]:
        bad.append("labels of %s: vsebuild %s, ctest %s" % (n, sorted(ours[n]), sorted(theirs[n][0])))
# Tests vsebuild does not list yet (KNOWN-ISSUES.md): docgen's samples check needs the libraries' paths in link order; the
# abi_check_library tests read the shared library CMake builds.
not_yet = {"docs_samples", "abi_check_library", "abi_check_library_asan", "abi_check_library_tsan",
           "test_phase_labels"}
for n in sorted(theirs):
    if theirs[n][1] in programs and n not in ours and n not in not_yet:
        bad.append("only in ctest: " + n)
print("test_runner_check: %d tests listed, %d executables compared" % (len(ours), len(programs)))
if len(ours) == 0:
    bad.append("vsebuild listed no test")
for b in bad[:int(os.environ.get("CHECK_LINES", "40"))]:
    print("  " + b)
sys.exit(1 if bad else 0)
PY

# The selection and the dry run on the same tree: the build plan is the vsebuild one, and a scoped run says what was left out.
dry=$("$tool" test --root "$root" --build-dir "$work/tree" --flavor all --all --no-build --dry-run "${targets[@]}")
echo "$dry" | grep -q "^would build: vsebuild build --flavor all$" || { echo "test_runner_check: the dry run does not say it would build with vsebuild:"; echo "$dry"; exit 1; }
echo "$dry" | grep -Eq "^would run [0-9]+ of [0-9]+ tests \(phases: all; flavors: all; display: included; crash tests: included; soak: included\)$" ||
  { echo "test_runner_check: the dry run of --all has no 'would run X of Y' line:"; echo "$dry"; exit 1; }
scoped=$("$tool" test --root "$root" --build-dir "$work/tree" --flavor all --no-build --dry-run 3 "${targets[@]}" 2>&1 || true)
echo "$scoped" | grep -Eq "phases: 3; flavors: all; display: (included|excluded); crash tests: excluded; soak: excluded" ||
  { echo "test_runner_check: a scoped dry run does not leave the crash and soak tests out:"; echo "$scoped"; exit 1; }
echo "test_runner_check: the dry runs say what they build and run"

# build_paths.h of each flavor: the CMake tree's header and vsebuild's name every path alike (relative to each tree's roots), for the
# names both have (vsebuild has no build file for some programs yet).
python3 -I - "$root" "$cmake_dir" "$work/tree" <<'PY'
import re, sys
root, cmake_dir, tree = [p.rstrip("/") for p in sys.argv[1:4]]
def read(path, build):
    out = {}
    for line in open(path, encoding="utf-8"):
        m = re.match(r'inline constexpr (?:wchar_t|char) (\w+)\[\] = L?"(.*)";', line)
        if m:
            v = m.group(2).replace(root, "<root>")
            out[m.group(1)] = v.replace(build, "<build>")
    return out
bad = []
common = 0
for flavor in ("plain", "asan", "tsan"):
    try:
        ours = read(tree + "/generated/" + flavor + "/build_paths.h", tree)
    except FileNotFoundError:
        continue  # the tree built no target of this flavor
    theirs = read(cmake_dir + "/generated/" + flavor + "/build_paths.h", cmake_dir)
    for name, value in ours.items():
        if name not in theirs:
            bad.append("%s (%s): only in vsebuild" % (name, flavor))
        else:
            common += 1
            # a program's file is named by each tree's own layout: compare what is left of the build root by its leaf
            if value != theirs[name] and value.rsplit("/", 1)[-1] != theirs[name].rsplit("/", 1)[-1]:
                bad.append("%s (%s): vsebuild %s, CMake %s" % (name, flavor, value, theirs[name]))
print("test_runner_check: build_paths.h: %d names compared" % common)
if common < 30:
    bad.append("fewer names compared than expected")
for b in bad[:30]:
    print("  " + b)
sys.exit(1 if bad else 0)
PY
