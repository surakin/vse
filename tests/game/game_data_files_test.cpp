#include "data_files.h"

#include "io/file.h"
#include "io/file_system.h"
#include "temp_dir.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

TEST_CASE("Game data files: a folder with the pak is a package and everything is taken from it", "[game][package]")
{
    io_test::TempDir dir;
    const game::DataFiles plain = game::FindDataFiles(dir.Path());
    CHECK(io::IsFile(io::Path(plain.pak.View())));  // the pak the build minted
    CHECK(io::IsFile(io::Path(plain.ui_font.View())));
    CHECK(io::IsFile(io::Path(plain.text_font.View())));

    REQUIRE(io::WriteFile(dir.Path().Join(StringView("game.pak")), "x", 1).Ok());
    CHECK(game::FindDataFiles(dir.Path()).pak.View() == plain.pak.View());  // as in the build's own tree
    const io::Path fonts = dir.Path().Join(StringView("fonts"));
    REQUIRE(io::CreateDirectories(fonts).Ok());
    REQUIRE(io::WriteFile(fonts.Join(StringView("Kenney Future.ttf")), "x", 1).Ok());
    const game::DataFiles packaged = game::FindDataFiles(dir.Path());
    CHECK(packaged.pak.View().StartsWith(dir.Path().View()));
    CHECK(packaged.ui_font.View().StartsWith(dir.Path().View()));
    CHECK(packaged.text_font.View().StartsWith(dir.Path().View()));
}
