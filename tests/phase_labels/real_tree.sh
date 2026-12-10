#!/usr/bin/env bash
# The phase labels of the real tree: the listing `vsebuild test --list` gives for this build tree (plain and the sanitizer flavors it has built), checked against
# tests/phases.txt by phase_labels_check: each test has one phase label, no line of the map is unused (Linux only: the other platforms
# build fewer layers on some days), and each phase has the sanitizer flavors the map lists for the platform.
#
#   tests/phase_labels/real_tree.sh <source root> <build tree> <vsebuild> <phase_labels_check> <work directory>
set -euo pipefail
[ $# -eq 5 ] || { echo "usage: real_tree.sh <source root> <build tree> <vsebuild> <phase_labels_check> <work directory>" >&2; exit 64; }
root=$1 tree=$2 tool=$3 check=$4 work=$5
mkdir -p "$work"
# Which flavors to build and check. flavor_targets.txt names every flavor the tree is configured for, and building a whole
# one does not fit in the test's time (CI builds plain only): plain always, a sanitizer flavor only when all its test
# executables are already on disk (one program left by a scoped run does not count).
flavors=plain
for flavor in asan tsan; do
  listed=0 missing=0
  while IFS='|' read -r f name program; do
    case "$f|$name" in "$flavor|"*_tests*) listed=1; [ -x "$program" ] || missing=1 ;; esac
  done <"$tree/flavor_targets.txt"
  if [ $listed -eq 1 ] && [ $missing -eq 0 ]; then flavors=$flavors,$flavor; fi
done
echo "real_tree: flavors checked: $flavors"
flavor_options=()
for f in ${flavors//,/ }; do flavor_options+=(--flavor "$f"); done
# Every test program of those flavors must exist, or the listing has gaps and the unused-line check blames the map (a scoped
# run builds only some).
"$tool" build --root "$root" --build-dir "$tree" "${flavor_options[@]}" >"$work/build.log" 2>&1 || { cat "$work/build.log"; exit 1; }
"$tool" test --root "$root" --build-dir "$tree" "${flavor_options[@]}" --all --no-build --list >"$work/listing.txt"
case "$(uname -s)" in
  Linux) platform=linux; unused=(--check-unused) ;;
  Darwin) platform=macos; unused=() ;;
  *) echo "real_tree: unknown system: skipped"; exit 77 ;;
esac
"$check" --map "$root/tests/phases.txt" --listing "$work/listing.txt" --check-flavors --platform "$platform" \
  --built-flavors "$flavors" ${unused[@]+"${unused[@]}"} --current-phase-file "$root/CURRENT_PHASE" --side-phases-file "$root/SIDE_PHASES"
