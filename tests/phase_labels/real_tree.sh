#!/usr/bin/env bash
# The phase labels of the real tree: the listing `vsebuild test --list` gives for this build tree (every flavor it built), checked against
# tests/phases.txt by phase_labels_check: each test has one phase label, no line of the map is unused (Linux only: the other platforms
# build fewer layers on some days), and each phase has the sanitizer flavors the map lists for the platform.
#
#   tests/phase_labels/real_tree.sh <source root> <build tree> <vsebuild> <phase_labels_check> <work directory>
set -euo pipefail
[ $# -eq 5 ] || { echo "usage: real_tree.sh <source root> <build tree> <vsebuild> <phase_labels_check> <work directory>" >&2; exit 64; }
root=$1 tree=$2 tool=$3 check=$4 work=$5
mkdir -p "$work"
# Every test program of the tree must exist, or the listing has gaps and the unused-line check blames the map (a scoped run builds only some).
"$tool" build --root "$root" --build-dir "$tree" --flavor all >"$work/build.log" 2>&1 || { cat "$work/build.log"; exit 1; }
"$tool" test --root "$root" --build-dir "$tree" --flavor all --all --no-build --list >"$work/listing.txt"
# The flavors the tree built: the first column of its list of programs.
flavors=$(cut -d'|' -f1 "$tree/flavor_targets.txt" | sort -u | paste -sd, -)
case "$(uname -s)" in
  Linux) platform=linux; unused=(--check-unused) ;;
  Darwin) platform=macos; unused=() ;;
  *) echo "real_tree: unknown system: skipped"; exit 77 ;;
esac
"$check" --map "$root/tests/phases.txt" --listing "$work/listing.txt" --check-flavors --platform "$platform" \
  --built-flavors "$flavors" ${unused[@]+"${unused[@]}"} --current-phase-file "$root/CURRENT_PHASE" --side-phases-file "$root/SIDE_PHASES"
