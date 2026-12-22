#!/bin/bash
# Mints the Metal libraries (shaders/<name>.metallib.inc) of the shaders named on the command line, on a Mac: the steps
# `shaders_check` compares with (slangc -> metal_mint -> shader_mint), because `vsebuild build shaders` makes the SPIR-V only.
#
#   scripts/mint-metallib.sh [--build-dir DIR] [--slangc PATH] particle.vert particles_sim.comp ...
#
# The tree must have built `metal_mint` and `shader_mint` (`vsebuild build metal_mint shader_mint`). The SPIR-V and the
# reflection it makes must equal the committed ones, or nothing is written for that shader. A `particles_*` shader is
# minted precise (no fast math, no fused multiply-add), as its SPIR-V is.
set -e
root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/vse-macos-clang-arm64"
slangc="$HOME/tools/slang-2026.18.2/bin/slangc"
while [ $# -gt 0 ]; do
    case "$1" in
        --build-dir) build="$2"; shift 2 ;;
        --slangc) slangc="$2"; shift 2 ;;
        *) break ;;
    esac
done
work="$(mktemp -d "${TMPDIR:-/tmp}/mint-metallib.XXXXXX")"
trap 'rm -rf "$work"' EXIT
for sh in "$@"; do
    case "${sh##*.}" in vert) stage=vertex ;; frag) stage=fragment ;; comp) stage=compute ;; *) echo "no stage in $sh" >&2; exit 2 ;; esac
    spirv_extra=""
    precise=""
    case "$sh" in particles_*) spirv_extra="-fp-mode precise"; precise="--precise" ;; esac
    sym=$(echo "$sh" | awk -F'[._]' '{o="k"; for (i = 1; i <= NF; i++) { o = o toupper(substr($i, 1, 1)) substr($i, 2) }; print o}')
    # shellcheck disable=SC2086
    "$slangc" "$root/shaders/$sh.slang" -target spirv -profile spirv_1_5 -entry main -stage $stage -matrix-layout-column-major -O2 \
        $spirv_extra -o "$work/$sh.spv" -reflection-json "$work/$sh.json"
    "$slangc" "$root/shaders/$sh.slang" -target metal -entry main -stage $stage -matrix-layout-column-major -O2 \
        -DENGINE_TARGET_METAL=1 -o "$work/$sh.metal" -reflection-json "$work/$sh.metal.json" 2>/dev/null
    # shellcheck disable=SC2086
    "$build/tools/metal_mint/metal_mint" --source "$work/$sh.metal" --stage $stage --out "$work/$sh.metallib" \
        --info "$work/$sh.info" $precise
    "$build/tools/shader_mint/shader_mint" --name "$sym" --source "$sh.slang" --compiler "slangc v2026.18.2" \
        --spv "$work/$sh.spv" --reflection "$work/$sh.json" --spv-out "$work/$sh.spv.inc" --refl-out "$work/$sh.refl.inc" \
        --metal-reflection "$work/$sh.metal.json" --metallib "$work/$sh.metallib" --metallib-info "$work/$sh.info" \
        --metallib-out "$work/$sh.metallib.inc"
    cmp "$work/$sh.spv.inc" "$root/shaders/$sh.spv.inc"
    cmp "$work/$sh.refl.inc" "$root/shaders/$sh.refl.inc"
    cp "$work/$sh.metallib.inc" "$root/shaders/$sh.metallib.inc"
    echo "minted shaders/$sh.metallib.inc"
done
