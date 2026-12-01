#!/usr/bin/env bash
# The tool builds itself: bootstrap.sh builds vsebuild, that tool configures a tree for the linux configuration and builds
# the target vsebuild from the scan and its own rules, and the two tools plan the same build (equal --plan-digest).
#
#   tests/vsebuild/self_host_check.sh <source root> <c++ compiler> <work directory>
#
# The tree is configured with unity builds off for now: a unity object of the debug library holds the whole crash layer,
# whose vendored libraries have no build files yet; one object per source lets the static link take only what the tool
# uses, as bootstrap.cpp does.
set -euo pipefail
[ $# -eq 3 ] || { echo "usage: self_host_check.sh <source root> <c++ compiler> <work directory>" >&2; exit 64; }
root=$1 cxx=$2 work=$3
rm -rf "$work"
mkdir -p "$work"
work=$(cd "$work" && pwd)
"$root/bootstrap.sh" --cxx "$cxx" --out "$work/boot/vsebuild"
boot="$work/boot/vsebuild"
tree="$work/tree"
# Configured from the work directory with a relative --build-dir: configure keeps the tree's absolute path (its probes and
# cache name files under it, which a build run from elsewhere must find).
out=$(cd "$work" && "$boot" configure linux --root "$root" --build-dir tree --unity off)
case "$out" in
  *"build tree:    $tree"*) ;;
  *) echo "$out"; echo "self_host_check: configure did not make the build tree absolute"; exit 1 ;;
esac
[ -s "$tree/compile_commands.json" ] || { echo "self_host_check: configure wrote no compile_commands.json"; exit 1; }
status=0
"$boot" build vsebuild --root "$root" --build-dir "$tree" --config windows-msvc >/dev/null 2>&1 || status=$?
[ $status -eq 2 ] || { echo "self_host_check: a --config the tree is not should exit 2, exited $status"; exit 1; }
"$boot" build vsebuild --root "$root" --build-dir "$tree" --jobs 8
self="$tree/tools/vsebuild/vsebuild"
[ -x "$self" ] || { echo "self_host_check: no self-built tool at $self"; exit 1; }
"$self" version
a=$("$boot" build vsebuild --root "$root" --build-dir "$tree" --plan-digest)
b=$("$self" build vsebuild --root "$root" --build-dir "$tree" --plan-digest)
echo "bootstrapped: $a"
echo "self-built:   $b"
[ "$a" = "$b" ] || { echo "self_host_check: the two tools plan different builds"; exit 1; }
# A second build by the self-built tool finds everything up to date, and leaves the tree's choices and description alone.
stamps() { stat -c '%n %y' "$tree/vsebuild.conf" "$tree/.vsebuild/configured.txt"; }
before=$(stamps)
out=$("$self" build vsebuild --root "$root" --build-dir "$tree")
[ "$(stamps)" = "$before" ] || { echo "self_host_check: a build rewrote the tree's configuration files"; exit 1; }
echo "$out"
case "$out" in
  *" 0 ran, "*" 0 failed, 0 not run"*) ;;
  *) echo "self_host_check: a second build ran commands"; exit 1 ;;
esac
echo "self_host_check: passed"
