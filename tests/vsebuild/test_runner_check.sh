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
         spatial_tests storage_tests net_tests_sockets)

rm -rf "$work"
mkdir -p "$work"
"$tool" configure linux --root "$root" --build-dir "$work/tree" >/dev/null
"$tool" build --root "$root" --build-dir "$work/tree" --flavor all "${targets[@]}" >"$work/build.log" 2>&1 \
  || { cat "$work/build.log"; echo "test_runner_check: the build failed" >&2; exit 1; }
"$tool" test --root "$root" --build-dir "$work/tree" --flavor all --all --no-build --list "${targets[@]}" >"$work/vsebuild.txt"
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
bad = []
for n in sorted(ours):
    if "compile_fail" in ours[n]:
        continue  # CMake checks these at configure time (try_compile), not as tests
    if n not in theirs:
        bad.append("only in vsebuild: " + n)
    elif ours[n] != theirs[n][0]:
        bad.append("labels of %s: vsebuild %s, ctest %s" % (n, sorted(ours[n]), sorted(theirs[n][0])))
for n in sorted(theirs):
    if theirs[n][1] in programs and n not in ours:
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
