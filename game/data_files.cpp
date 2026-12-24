#include "data_files.h"

#include "build_paths.h"
#include "io/file_system.h"

namespace game
{

using namespace vse;

namespace
{

String<HeapAllocator> Text(StringView text)
{
    return String<HeapAllocator>(HeapAllocator::Default(), text);
}

}  // namespace

DataFiles FindDataFiles(const io::Path& program_folder)
{
    DataFiles files;
    const io::Path pak = program_folder.Join(StringView("game.pak"));
    const io::Path fonts = program_folder.Join(StringView("fonts"));
    // The pak alone does not make a package: the build writes one beside the program too.
    if (!program_folder.View().Empty() && io::IsFile(pak) && io::IsFile(fonts.Join(StringView("Kenney Future.ttf"))))
    {
        files.pak = Text(pak.View());
        files.ui_font = Text(fonts.Join(StringView("Kenney Future.ttf")).View());
        files.text_font = Text(fonts.Join(StringView("LiberationSans-Regular.ttf")).View());
        return files;
    }
    files.pak = Text(StringView(GAME_PAK_FILE));
    files.ui_font = Text(StringView(GAME_ASSETS_DIR "/fonts/Kenney Future.ttf"));
    files.text_font = Text(StringView(build_paths::LIBERATION_SANS_FONT_FILE));
    return files;
}

}  // namespace game
