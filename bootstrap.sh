#!/usr/bin/env bash
# Builds vsebuild, the engine's build tool, with one compiler command and no other build tool.
#
#   ./bootstrap.sh [--cxx COMPILER] [--out FILE]
#
# The compiler: --cxx, else $CXX, else clang++ if installed, else g++ (on macOS the Command Line Tools' clang++). The
# output: build/bootstrap/vsebuild (--out changes it). The tool is compiled from tools/vsebuild/bootstrap.cpp (on macOS with
# tools/vsebuild/macos/bootstrap_macos.mm beside it), which names
# every source it needs, with the options the engine's own code is built with: C++20, no exceptions, no RTTI, warnings
# as errors. Windows: bootstrap.ps1, from PowerShell (this script refuses to run there: the Windows build needs MSVC's
# defines, libraries and manifest, which bootstrap.ps1 sets up).
set -euo pipefail

root=$(cd "$(dirname "$0")" && pwd)
cxx=${CXX:-}
out="$root/build/bootstrap/vsebuild"
usage() { echo "bootstrap.sh: $1 (usage: ./bootstrap.sh [--cxx COMPILER] [--out FILE])" >&2; exit 64; }
while [ $# -gt 0 ]; do
  case "$1" in
    --cxx) [ $# -ge 2 ] || usage "--cxx needs a compiler"; cxx=$2; shift 2 ;;
    --cxx=*) cxx=${1#--cxx=}; shift ;;
    --out) [ $# -ge 2 ] || usage "--out needs a file"; out=$2; shift 2 ;;
    --out=*) out=${1#--out=}; shift ;;
    -h|--help) sed -n '2,/^set -euo/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) usage "unknown argument '$1'" ;;
  esac
done
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) echo "bootstrap.sh: on Windows run .\\bootstrap.ps1 from PowerShell" >&2; exit 2 ;;
esac
if [ -z "$cxx" ]; then
  if command -v clang++ >/dev/null 2>&1; then
    cxx=clang++
  elif command -v g++ >/dev/null 2>&1; then
    cxx=g++
  else
    echo "bootstrap.sh: no C++ compiler found: install clang++ (or g++), or name one with --cxx (BUILD.md lists the versions)" >&2
    exit 2
  fi
fi
# A compiler may come with a launcher in front of it (CXX="ccache clang++"): split it into words.
read -r -a cxx_words <<<"$cxx"
[ ${#cxx_words[@]} -gt 0 ] || { echo "bootstrap.sh: the compiler is empty" >&2; exit 2; }
for word in "${cxx_words[@]}"; do
  command -v "$word" >/dev/null 2>&1 || { echo "bootstrap.sh: '$word' (from the compiler '$cxx') was not found" >&2; exit 2; }
done

flags=(-std=c++20 -fno-exceptions -fno-rtti -fno-stack-protector -ffp-contract=off -fno-fast-math -Wall -Wextra -Werror
       -g -O1 -I"$root/engine/foundation" -I"$root/engine" -I"$root/tools/vsebuild" -I"$root/third_party/kwsys_regex")
libs=(-pthread)
inputs=("$root/tools/vsebuild/bootstrap.cpp")
case "$(uname -s)" in
  Darwin)
    # The macOS backends include Objective-C++ (ARC): a second input of the same command, and the frameworks the
    # foundation links (CoreGraphics and Foundation for the os layer, CoreServices for the file layer).
    flags+=(-fasynchronous-unwind-tables -fobjc-arc)
    # The SDK: /usr/bin/clang++ adds it, the Command Line Tools' own clang++ does not.
    if [ -z "${SDKROOT:-}" ]; then
      sdk=$(xcrun --show-sdk-path 2>/dev/null || true)
      [ -z "$sdk" ] || flags+=(-isysroot "$sdk")
    fi
    inputs+=("$root/tools/vsebuild/macos/bootstrap_macos.mm")
    libs+=(-framework Foundation -framework CoreGraphics -framework CoreServices) ;;
  Linux) libs+=(-ldl) ;;
esac

mkdir -p "$(dirname "$out")"
command=("${cxx_words[@]}" "${flags[@]}" "${inputs[@]}" -o "$out.tmp" "${libs[@]}")
printf 'bootstrap.sh:'; printf ' %q' "${command[@]}"; printf '\n'
"${command[@]}"
mv -f "$out.tmp" "$out"
echo "bootstrap.sh: built $out"
