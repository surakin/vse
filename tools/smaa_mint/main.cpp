// smaa_mint: writes the SMAA lookup tables as the include file the renderer compiles.
//
//   smaa_mint --out engine/renderer/smaa_tables.inc
//
// Never linked into the engine; run it after a change to the generator and commit the result.
#include "io/file.h"
#include "io/path.h"
#include "log/output.h"
#include "os/command_line.h"
#include "tables.h"

using namespace vse;

int main(int argc, char** argv)
{
    static constexpr os::CommandLineOption kOptions[] = {{"out", true}};
    const os::CommandLine<HeapAllocator> line(HeapAllocator::Default(), argc, argv,
                                              Span<const os::CommandLineOption>(kOptions, 1));
    if (!line.Ok())
    {
        out::PrintError("smaa_mint: %s\n", line.Error().Data());
        return 64;
    }
    io::Path path;
    const StringView out_file(line.OptionOr("out", ""));
    if (out_file.Empty() || !io::Path::Parse(out_file, io::NativePathStyle(), &path))
    {
        out::PrintError("smaa_mint: --out FILE is required\n");
        return 64;
    }
    const Vector<u8> text = smaa_mint::MakeIncludeFile();
    if (!io::WriteFileAtomic(path, text.Data(), text.Size(), 0644).Ok())
    {
        out::PrintError("smaa_mint: cannot write the output file\n");
        return 1;
    }
    return 0;
}
