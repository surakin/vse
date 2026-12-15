#!/usr/bin/env bash
# bootstrap.sh builds vsebuild into a fresh directory with the given compiler, and the tool it built runs.
#
#   tests/vsebuild/bootstrap_smoke.sh <bootstrap.sh> <c++ compiler> <work directory>
set -euo pipefail
[ $# -eq 3 ] || { echo "usage: bootstrap_smoke.sh <bootstrap.sh> <c++ compiler> <work directory>" >&2; exit 64; }
bootstrap=$1 cxx=$2 work=$3
rm -rf "$work"
mkdir -p "$work"
"$bootstrap" --cxx "$cxx" --out "$work/vsebuild"
[ -x "$work/vsebuild" ] || { echo "bootstrap_smoke: no tool at $work/vsebuild"; exit 1; }
[ ! -e "$work/vsebuild.tmp" ] || { echo "bootstrap_smoke: the temporary output was left behind"; exit 1; }
# --help prints the whole usage comment of the script, down to its last sentence (it once stopped after a fixed line).
help=$("$bootstrap" --help)
case "$help" in
  *"which bootstrap.ps1 sets up)."*) ;;
  *) echo "bootstrap_smoke: 'bootstrap.sh --help' stops before the end of its usage text"; exit 1 ;;
esac
out=$("$work/vsebuild" version)
echo "$out"
case "$out" in
  "vsebuild "*"compiler: "*) ;;
  *) echo "bootstrap_smoke: 'vsebuild version' printed something else"; exit 1 ;;
esac
status=0
"$work/vsebuild" clean --build-dir "$work/not-a-tree" >/dev/null 2>&1 || status=$?
[ $status -eq 2 ] || { echo "bootstrap_smoke: 'vsebuild clean' in a directory that is not a tree should exit 2, exited $status"; exit 1; }
status=0
"$work/vsebuild" no-such-command >/dev/null 2>&1 || status=$?
[ $status -eq 64 ] || { echo "bootstrap_smoke: an unknown command should exit 64, exited $status"; exit 1; }
status=0
"$work/vsebuild" test --plan-digest >/dev/null 2>&1 || status=$?
[ $status -eq 64 ] || { echo "bootstrap_smoke: 'vsebuild test --plan-digest' should exit 64 (the build's plan options are not the test command's), exited $status"; exit 1; }
echo "bootstrap_smoke: passed"
