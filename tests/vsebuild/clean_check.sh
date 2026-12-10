#!/usr/bin/env bash
# `vsebuild clean` on a real small tree: a built tree is cleaned for one flavor, one target and everything; the next build
# runs the commands a fresh tree's build runs; the configuration stays; a directory that is not a tree is refused.
#
#   tests/vsebuild/clean_check.sh <source root> <vsebuild> <work directory>
set -euo pipefail
[ $# -eq 3 ] || { echo "usage: clean_check.sh <source root> <vsebuild> <work directory>" >&2; exit 64; }
root=$1 tool=$2 work=$3
tree=$work/tree
rm -rf "$work"
mkdir -p "$work"
fail() { echo "clean_check: $*" >&2; exit 1; }
v() { "$tool" "$@" --root "$root" --build-dir "$tree"; }
ran() { sed -n 's/^vsebuild build: \([0-9]*\) ran.*/\1/p'; }
# The whole output is read before it is searched: `| grep -q` closes the pipe at its first match, the tool dies writing the
# next line (SIGPIPE) and `pipefail` fails the check.
says() { local pattern=$1 out; shift; out=$(v "$@") && grep -q -- "$pattern" <<<"$out"; }

"$tool" configure linux --root "$root" --build-dir "$tree" >/dev/null
fresh=$(v build --flavor plain --flavor asan process_child | ran)
[ "$fresh" -gt 0 ] || fail "the fresh build ran nothing"
plain=$tree/tests/vsebuild/process_child
asan=$tree/tests/vsebuild/process_child_asan
[ -x "$plain" ] && [ -x "$asan" ] || fail "the built programs are missing: $plain $asan"

# A dry run lists and removes nothing.
says "would remove" clean --dry-run || fail "--dry-run did not say what it would remove"
[ -x "$plain" ] && [ -x "$asan" ] || fail "--dry-run removed a file"

# One flavor: the other stays.
v clean --flavor asan >/dev/null
[ ! -e "$asan" ] || fail "--flavor asan left the asan program"
[ -x "$plain" ] || fail "--flavor asan removed the plain program"

# A target by name, and its objects go with it; the build state forgets them, so the next build runs what a fresh one ran.
v clean process_child >/dev/null
[ ! -e "$plain" ] || fail "clean process_child left the program"
[ -f "$tree/vsebuild.conf" ] || fail "clean removed the configuration"
again=$(v build --flavor plain --flavor asan process_child | ran)
[ "$again" = "$fresh" ] || fail "the build after a clean ran $again commands, a fresh tree $fresh"

# Everything, twice: the second finds nothing.
v clean >/dev/null
[ ! -e "$plain" ] && [ ! -e "$asan" ] || fail "clean left a program"
says "nothing to clean" clean || fail "the second clean did not find nothing"
again=$(v build --flavor plain --flavor asan process_child | ran)
[ "$again" = "$fresh" ] || fail "the build after a second clean ran $again commands, a fresh tree $fresh"

# A directory of the tree that is a link out of it: what the plan names behind it is not removed, the link is not followed.
v build --flavor plain process_child >/dev/null
mkdir -p "$work/elsewhere"
echo keep >"$work/elsewhere/file"
mv "$tree/tests/vsebuild/process_child.dir" "$work/elsewhere/objects"
ln -s "$work/elsewhere/objects" "$tree/tests/vsebuild/process_child.dir"
[ -n "$(ls "$work/elsewhere/objects")" ] || fail "the planted objects are missing"
says "were left alone\|removed" clean --flavor plain || fail "clean said nothing"
[ -n "$(ls "$work/elsewhere/objects")" ] || fail "clean removed through a link out of the tree"
[ -f "$work/elsewhere/file" ] || fail "clean removed a file outside the tree"

# --tests removes the logs and scratch files, and only with it.
mkdir -p "$tree/Testing" "$tree/test-tmp/x"
echo l >"$tree/Testing/log"
v clean >/dev/null
[ -f "$tree/Testing/log" ] || fail "clean removed the test logs without --tests"
v clean --tests >/dev/null
[ ! -e "$tree/Testing/log" ] && [ ! -e "$tree/test-tmp" ] || fail "--tests left the test logs or scratch files"

# Everything but the configuration.
v clean --all-files >/dev/null
[ -f "$tree/vsebuild.conf" ] || fail "--all-files removed the configuration"
[ -n "$(ls "$work/elsewhere/objects")" ] && [ -f "$work/elsewhere/file" ] || fail "--all-files removed through a link out of the tree"
[ ! -e "$tree/tests/vsebuild/process_child" ] || fail "--all-files left the build"
v build --flavor plain process_child >/dev/null || fail "the tree does not build after --all-files"

# Not a build tree.
if "$tool" clean --root "$root" --build-dir "$work/elsewhere" >/dev/null 2>&1; then fail "clean accepted a directory that is not a build tree"; fi
[ -f "$work/elsewhere/file" ] || fail "clean touched a directory that is not a build tree"
echo "clean_check: ok"
