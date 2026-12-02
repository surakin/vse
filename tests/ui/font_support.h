#pragma once

#include <catch2/catch_test_macros.hpp>

#include "io/path.h"
#include "text/font.h"
#include "build_paths.h"

// The shipped font opened for the UI tests that draw text.
namespace ui_test
{

struct Opened
{
    vse::text::FontLibrary library;
    vse::text::Font font;
    Opened()
    {
        REQUIRE(library.Initialize().Ok());
        vse::text::FontOptions options;
        REQUIRE(vse::text::Font::OpenFile(library,
                                          vse::io::Path(vse::StringView(vse::build_paths::LIBERATION_SANS_FONT_FILE)),
                                          options, &font)
                    .Ok());
    }
};

}  // namespace ui_test
