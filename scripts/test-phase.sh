#!/usr/bin/env bash
# The tests of the current phase, or of the phases a change touched: a thin wrapper over `vsebuild test`, which has these options and
# prints the same last line (`ran X of Y tests (phases ...)`). Kept for habit and for the documents that name it.
#
#   scripts/test-phase.sh [N | --current | --affected | --all] [vsebuild test options]
#   scripts/test-phase.sh --start-day                         records the commit a day starts from
#
# The tool is $VSEBUILD, else the bootstrapped build/bootstrap/vsebuild (`./bootstrap.sh`; `bootstrap.ps1` on Windows), else the first
# build/*/tools/vsebuild/vsebuild a CMake tree made. The tree is the one `vsebuild configure <configuration>` made (build/vse-<configuration>);
# name another with --build-dir. On Windows run it with Git for Windows' bash.
# The script that drove CMake and ctest is scripts/test-phase-cmake.sh (it goes with CMake).
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tool="${VSEBUILD:-}"
if [ -z "$tool" ]; then
    for candidate in "$root/build/bootstrap/vsebuild" "$root/build/bootstrap/vsebuild.exe" "$root"/build/*/tools/vsebuild/vsebuild; do
        if [ -x "$candidate" ]; then tool="$candidate"; break; fi
    done
fi
[ -n "$tool" ] && [ -x "$tool" ] || { echo "test-phase: the build tool is missing: run ./bootstrap.sh (bootstrap.ps1 on Windows), or set VSEBUILD" >&2; exit 2; }
# A tool older than its sources selects and builds by the old rules: say so (the bootstrap takes a few seconds).
if [ -n "$(find "$root/tools/vsebuild" "$root/engine/foundation" -name '*.cpp' -newer "$tool" -print -quit 2>/dev/null)" ]; then
    echo "test-phase: warning: the build tool is older than its sources: ./bootstrap.sh builds it again" >&2
fi
exec "$tool" test --root "$root" "$@"
