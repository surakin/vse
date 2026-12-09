#!/usr/bin/env bash
# The stack-trace test in a binary with no symbols: a stripped copy of the test executable runs the case that checks the frames fall
# back to module and offset (the case skips in the normal executable).
#
#   tests/debug/stripped_trace.sh <debug_tests executable> <work directory>
#
# Exit 77 (skipped) without a `strip` program.
set -euo pipefail
[ $# -eq 2 ] || { echo "usage: stripped_trace.sh <debug_tests executable> <work directory>" >&2; exit 64; }
exe=$1 work=$2
command -v strip >/dev/null || { echo "stripped_trace: strip is not installed: skipped"; exit 77; }
mkdir -p "$work"
strip -o "$work/debug_tests.stripped" "$exe"
ENGINE_EXPECT_STRIPPED_BINARY=1 "$work/debug_tests.stripped" "In a stripped binary the frames fall back to module and offset"
