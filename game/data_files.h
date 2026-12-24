#pragma once

#include "io/path.h"
#include "string/string.h"

//! Where the game finds the files it reads: beside the program when it was packaged (`scripts/package-game.sh`), else
//! where the build that made it keeps them.

namespace game
{

struct DataFiles
{
    vse::String<vse::HeapAllocator> pak = vse::String<vse::HeapAllocator>(vse::HeapAllocator::Default(),
                                                                          vse::StringView());
    vse::String<vse::HeapAllocator> ui_font = vse::String<vse::HeapAllocator>(vse::HeapAllocator::Default(),
                                                                              vse::StringView());
    vse::String<vse::HeapAllocator> text_font = vse::String<vse::HeapAllocator>(vse::HeapAllocator::Default(),
                                                                                vse::StringView());
};

// A folder with `game.pak` and the fonts in it is a package: every file is then taken from it, and none from the
// build's tree.
DataFiles FindDataFiles(const vse::io::Path& program_folder);

}  // namespace game
