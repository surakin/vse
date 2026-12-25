#!/usr/bin/env bash
# Which engine sources does the bootstrapped vsebuild need? The answer a static linker gives: start from the tool's own
# objects and keep adding every engine object that strongly defines a symbol something already kept leaves undefined.
#
#   tests/vsebuild/bootstrap_sources.sh --print [--cxx CXX] [--work DIR]
#       prints the needed engine sources (repo-relative, sorted), one per line
#   tests/vsebuild/bootstrap_sources.sh --check [--cxx CXX] [--work DIR]
#       compares that list with the #include lines of tools/vsebuild/bootstrap.cpp; exit 1 naming each missing or extra file
#
# Candidates: every .cpp under engine/foundation and engine/jobs for this platform, except the crash layer
# (engine/foundation/debug and the */debug/ backends: the bootstrap cannot build libbacktrace and sentry). A candidate that
# does not compile on its own here is reported and left out. Weak definitions (inline functions, templates) never pull an
# object in: every user has its own copy.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
mode=""
cxx=""
work=""
while [ $# -gt 0 ]; do
  case "$1" in
    --print|--check) mode=${1#--}; shift ;;
    --cxx) cxx=$2; shift 2 ;;
    --work) work=$2; shift 2 ;;
    *) echo "bootstrap_sources: unknown argument '$1'" >&2; exit 64 ;;
  esac
done
[ -n "$mode" ] || { echo "bootstrap_sources: --print or --check" >&2; exit 64; }
if [ -z "$cxx" ]; then
  if command -v clang++ >/dev/null 2>&1; then cxx=clang++; elif command -v g++ >/dev/null 2>&1; then cxx=g++; else
    echo "bootstrap_sources: no C++ compiler (clang++ or g++)" >&2; exit 2; fi
fi
nm_tool=nm
command -v "$nm_tool" >/dev/null 2>&1 || { echo "bootstrap_sources: nm not found" >&2; exit 2; }
if [ -z "$work" ]; then work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; fi
mkdir -p "$work"
work=$(cd "$work" && pwd)  # absolute: the script works from the repository root below
# Nothing of an earlier run counts: the symbol tables are rebuilt and every object is compiled again.
rm -rf "$work/obj" "$work/defined.tsv" "$work/undefined.tsv" "$work/failed.txt"
mkdir -p "$work/obj"

case "$(uname -s)" in
  Linux) other='/(windows|macos)/' ;;
  Darwin) other='/(windows|linux)/' ;;
  *) other='/(linux|macos|posix)/' ;;
esac

cd "$root"
# The flags bootstrap.sh compiles with, minus the output.
flags=(-std=c++20 -fno-exceptions -fno-rtti -fno-stack-protector -ffp-contract=off -fno-fast-math -Wall -Wextra -Werror
       -O0 -Iengine/foundation -Iengine -Itools/vsebuild -Ithird_party/kwsys_regex)
if [ "$(uname -s)" = Darwin ]; then
  flags+=(-fasynchronous-unwind-tables -fobjc-arc)
  # The SDK, as bootstrap.sh gives it: the Command Line Tools' own clang++ does not add one.
  if [ -z "${SDKROOT:-}" ]; then
    sdk=$(xcrun --show-sdk-path 2>/dev/null || true)
    [ -z "$sdk" ] || flags+=(-isysroot "$sdk")
  fi
fi

# bash 3.2 (macOS) has no mapfile: read the lists line by line.
candidates=()
# On macOS the Objective-C++ backends (.mm) are candidates too (compiled with ARC, as bootstrap.sh does).
patterns=('engine/foundation/*.cpp' 'engine/jobs/*.cpp')
[ "$(uname -s)" = Darwin ] && patterns+=('engine/foundation/*.mm' 'engine/jobs/*.mm')
while IFS= read -r f; do candidates+=("$f"); done < <(git ls-files --cached --others --exclude-standard "${patterns[@]}" |
  grep -Ev '^engine/foundation/debug/|/debug/' | grep -Ev "$other" | sort)
tool=()
while IFS= read -r f; do tool+=("$f"); done < <(git ls-files --cached --others --exclude-standard 'tools/vsebuild/*.cpp' |
  grep -Ev '^tools/vsebuild/bootstrap\.cpp$|^tools/vsebuild/[a-z]+/bootstrap_[a-z]+\.(cpp|mm)$' | grep -Ev "$other" | sort)

WORK=$work
object_of() { printf '%s/obj/%s.o' "$WORK" "$(printf '%s' "$1" | tr '/' '_')"; }
export -f object_of
compile_one() {
  local src=$1 obj
  obj=$(object_of "$src")
  rm -f "$obj"
  if ! "$CXX" "${FLAGS[@]}" -c "$src" -o "$obj" 2>"$obj.err"; then
    echo "$src" >>"$WORK/failed.txt"
  fi
}
export -f compile_one
export CXX=$cxx WORK=$work
FLAGS_STR=$(printf '%q ' "${flags[@]}")
export FLAGS_STR
: >"$work/failed.txt"
printf '%s\n' "${candidates[@]}" "${tool[@]}" |
  xargs -P "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" -I{} bash -c 'eval "FLAGS=($FLAGS_STR)"; compile_one "$1"' _ {}

if grep -qxF -f <(printf '%s\n' "${tool[@]}") "$work/failed.txt" 2>/dev/null; then
  echo "bootstrap_sources: a tool source does not compile:" >&2
  grep -xF -f <(printf '%s\n' "${tool[@]}") "$work/failed.txt" | while read -r f; do cat "$(object_of "$f").err" >&2; done
  exit 2
fi
while read -r f; do [ -n "$f" ] && echo "bootstrap_sources: left out (does not compile alone here): $f" >&2; done <"$work/failed.txt"

# Symbol tables: strong definitions and undefined references per object.
for src in "${candidates[@]}" "${tool[@]}"; do
  obj=$(object_of "$src")
  [ -f "$obj" ] || continue
  "$nm_tool" -g --defined-only "$obj" | awk -v s="$src" '$2 ~ /^[TDBRSC]$/ {print s "\t" $3}' >>"$work/defined.tsv"
  "$nm_tool" -u "$obj" | awk -v s="$src" '{print s "\t" $NF}' >>"$work/undefined.tsv"
done

# The closure, computed by awk: kept starts as the tool's sources.
needed=$(awk -F'\t' -v tool="$(printf '%s ' "${tool[@]}")" '
  FILENAME == ARGV[1] { if (!($2 in def)) def[$2] = $1; next }
  { undef[$1] = undef[$1] " " $2 }
  END {
    n = split(tool, t, " "); for (i = 1; i <= n; i++) { kept[t[i]] = 1; queue[++q] = t[i] }
    for (h = 1; h <= q; h++) {
      m = split(undef[queue[h]], u, " ")
      for (j = 1; j <= m; j++) { s = def[u[j]]; if (s != "" && !(s in kept)) { kept[s] = 1; queue[++q] = s } }
    }
    for (s in kept) if (s !~ /^tools\/vsebuild\//) print s
  }' "$work/defined.tsv" "$work/undefined.tsv" | sort)

if [ "$mode" = print ]; then
  printf '%s\n' "$needed"
  exit 0
fi

case "$(uname -s)" in Linux) here=linux ;; Darwin) here=macos ;; *) here=windows ;; esac
# The engine sources bootstrap.cpp names for this platform: its own includes and those of <platform>/bootstrap_<platform>.cpp.
engine_includes() { [ -f "$1" ] && sed -nE 's@^#include "(\.\./)*(engine/[^"]*\.(cpp|mm))".*@\2@p' "$1"; return 0; }
platform_file=tools/vsebuild/$here/bootstrap_$here.cpp
[ -f "$platform_file" ] || platform_file=tools/vsebuild/$here/bootstrap_$here.mm
listed=$( { engine_includes tools/vsebuild/bootstrap.cpp; engine_includes "$platform_file"; } | sort)
# The tool's own sources: bootstrap.cpp includes every one of them (paths relative to tools/vsebuild), and the platform
# file those of its own directory (registry_windows.cpp).
tool_listed=$( { sed -n 's|^#include "\([^."][^"]*\.cpp\)".*|tools/vsebuild/\1|p' tools/vsebuild/bootstrap.cpp
  [ -f "$platform_file" ] && sed -n "s|^#include \"\\([^./\"][^/\"]*\\.cpp\\)\".*|tools/vsebuild/$here/\\1|p" "$platform_file"; } |
  grep -v '/bootstrap_' | sort)
status=0
while read -r f; do
  [ -n "$f" ] || continue
  echo "bootstrap_sources: tools/vsebuild/bootstrap.cpp (with $platform_file) misses $f (the tool needs it)"; status=1
done < <(comm -23 <(printf '%s\n' "$needed") <(printf '%s\n' "$listed"))
# The list is what any compiler needs, and GCC needs less than Clang (it leaves tty_log_device.cpp unreferenced), so
# only Clang can say that a name is one too many.
extra=1
"$cxx" --version 2>/dev/null | grep -qi clang && extra=0
while read -r f; do
  [ -n "$f" ] || continue
  echo "bootstrap_sources: tools/vsebuild/bootstrap.cpp (with $platform_file) names $f, which the tool does not need"
  [ $extra -eq 0 ] && status=1
done < <(comm -13 <(printf '%s\n' "$needed") <(printf '%s\n' "$listed"))
while read -r f; do
  [ -n "$f" ] || continue
  echo "bootstrap_sources: tools/vsebuild/bootstrap.cpp does not include the tool source $f"; status=1
done < <(comm -23 <(printf '%s\n' "${tool[@]}") <(printf '%s\n' "$tool_listed"))
while read -r f; do
  [ -n "$f" ] || continue
  echo "bootstrap_sources: tools/vsebuild/bootstrap.cpp includes $f, which is not a tool source"; status=1
done < <(comm -13 <(printf '%s\n' "${tool[@]}") <(printf '%s\n' "$tool_listed"))
[ $status -eq 0 ] && echo "bootstrap_sources: tools/vsebuild/bootstrap.cpp names exactly the $(printf '%s\n' "$needed" | grep -c .) engine sources the tool needs"
exit $status
