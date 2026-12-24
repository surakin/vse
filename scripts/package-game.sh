#!/bin/sh
# Copies the game into a folder that runs on its own: the program, its pak and fonts, and the licences that go with them.
#
#   scripts/package-game.sh <destination> [build tree]
#
# The build tree is build/vse-linux-release unless given; the game is built there first. The destination must not exist
# or be empty. Linux only; the system libraries the program links (the window system's, Vulkan's) are not copied.
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
if [ $# -lt 1 ] || [ $# -gt 2 ]; then
    echo "usage: scripts/package-game.sh <destination> [build tree]" >&2
    exit 2
fi
destination=$1
tree=${2:-$root/build/vse-linux-release}

if [ -e "$destination" ] && [ -n "$(ls -A "$destination")" ]; then
    echo "package-game: $destination is not empty" >&2
    exit 1
fi
if [ ! -d "$tree" ]; then
    echo "package-game: no build tree at $tree (vsebuild configure linux --build-type Release --build-dir $tree)" >&2
    exit 1
fi
"$root/build/bootstrap/vsebuild" build game --build-dir "$tree"

mkdir -p "$destination/fonts" "$destination/licenses/assets" "$destination/licenses/libraries"
cp "$tree/game/game" "$tree/game/game.pak" "$destination/"
cp "$root/game/assets/fonts/Kenney Future.ttf" "$root/assets/fonts/LiberationSans-Regular.ttf" "$destination/fonts/"
cp "$root/assets/fonts/LiberationSans-LICENSE.txt" "$destination/licenses/"
(cd "$root/game/assets" && find . -name License.txt) | while IFS= read -r file; do
    name=$(dirname "${file#./}" | tr / -)
    cp "$root/game/assets/$file" "$destination/licenses/assets/$name.txt"
done
for library in freetype libbacktrace libogg libpng libvorbis luajit sentry_native sqlite yyjson zlib; do
    for file in "$root/third_party/$library"/LICENSE* "$root/third_party/$library"/docs/FTL.TXT; do
        if [ -f "$file" ]; then
            cp "$file" "$destination/licenses/libraries/$library-$(basename "$file")"
        fi
    done
done
# Code that comes inside another library with a licence of its own, and is linked into the program.
cp "$root/third_party/sentry_native/external/breakpad/LICENSE" "$destination/licenses/libraries/breakpad-LICENSE"
cp "$root/third_party/sentry_native/external/third_party/lss/LICENSE" "$destination/licenses/libraries/lss-LICENSE"
cp "$root/third_party/sentry_native/vendor/libunwind/COPYING" "$destination/licenses/libraries/libunwind-COPYING"
echo "package-game: the game is in $destination"
