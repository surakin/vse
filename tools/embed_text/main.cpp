// embed_text: puts a text file into a C++ source. The template names a placeholder; the output is the template with the
// placeholder replaced by the input file's text, as the build writes demo_script.cpp for the script demo.
//
//   embed_text --template FILE --input FILE --placeholder NAME --out FILE
//   embed_text --stage DIR FILE...
//
// The second form copies the files into DIR (made if missing), each under its own file name: the sources a minter reads
// beside the blobs it writes.
//
// Never linked into the engine; it runs during the build.
#include "containers/vector.h"
#include "io/directory.h"
#include "io/file.h"
#include "io/path.h"
#include "log/output.h"
#include "os/command_line.h"
#include "string/string.h"

using namespace vse;

namespace
{

constexpr os::CommandLineOption kOptions[] = {
    {"template", true}, {"input", true}, {"placeholder", true}, {"out", true}, {"stage", true}};
using Line = os::CommandLine<HeapAllocator>;

bool ReadText(const Line& line, const char* option, String<HeapAllocator>* out)
{
    io::Path path;
    if (!io::Path::Parse(StringView(line.OptionOr(option, "")), io::NativePathStyle(), &path))
    {
        out::PrintError("embed_text: --%s is not a path\n", option);
        return false;
    }
    if (!io::ReadTextFile(path, out).Ok())
    {
        out::PrintError("embed_text: cannot read the file of --%s\n", option);
        return false;
    }
    return true;
}

int Stage(const Line& line)
{
    io::Path dir;
    if (!io::Path::Parse(StringView(line.OptionOr("stage", "")), io::NativePathStyle(), &dir) ||
        !io::Directory::CreateAll(dir).Ok())
    {
        out::PrintError("embed_text: cannot make the --stage directory\n");
        return 2;
    }
    for (usize i = 0; i < line.ArgCount(); ++i)
    {
        io::Path from;
        Vector<u8> bytes(HeapAllocator::Default());
        if (!io::Path::Parse(line.Arg(i), io::NativePathStyle(), &from) || !io::ReadFile(from, &bytes).Ok())
        {
            out::PrintError("embed_text: cannot read %s\n",
                            String<HeapAllocator>(HeapAllocator::Default(), line.Arg(i)).CStr());
            return 2;
        }
        if (!io::WriteFileAtomic(dir.Join(from.FileName()), bytes.Data(), bytes.Size(), 0644).Ok())
        {
            out::PrintError("embed_text: cannot write the copy of a file\n");
            return 2;
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    const Line line(HeapAllocator::Default(), argc, argv, Span<const os::CommandLineOption>(kOptions, 5));
    if (!line.Ok())
    {
        out::PrintError("embed_text: %s\n", line.Error().Data());
        return 64;
    }
    if (line.HasFlag("stage"))
    {
        return Stage(line);
    }
    String<HeapAllocator> wrapped(
        HeapAllocator::Default());  // `NAME` stands for `@NAME@` (an argument may not start with `@`)
    const StringView given(line.OptionOr("placeholder", ""));
    const bool already = given.Length() > 2 && given[0] == '@' && given[given.Length() - 1] == '@';
    wrapped.Append('@');
    wrapped.Append(already ? given.Substring(1, given.Length() - 2) : given);  // `@NAME@` is accepted as `NAME`
    wrapped.Append('@');
    const StringView placeholder = wrapped.View();
    if (placeholder.Length() == 2 || StringView(line.OptionOr("out", "")).Length() == 0)
    {
        out::PrintError("usage: embed_text --template FILE --input FILE --placeholder NAME --out FILE\n");
        return 64;
    }
    String<HeapAllocator> source(HeapAllocator::Default());
    String<HeapAllocator> input(HeapAllocator::Default());
    if (!ReadText(line, "template", &source) || !ReadText(line, "input", &input))
    {
        return 2;
    }
    const usize at = source.View().Find(placeholder);
    if (at == source.Length())
    {
        out::PrintError("embed_text: the template has no %s\n", line.OptionOr("placeholder", ""));
        return 2;
    }
    String<HeapAllocator> text(HeapAllocator::Default());
    // Every occurrence, as configure_file(@ONLY) replaces them.
    usize from = 0;
    for (;;)
    {
        const StringView rest = source.View().Substring(from);
        const usize here = rest.Find(placeholder);
        if (here == rest.Length())
        {
            break;
        }
        text.Append(rest.Substring(0, here));
        text.Append(input.View());
        from += here + placeholder.Length();
    }
    text.Append(source.View().Substring(from));
    io::Path path;
    if (!io::Path::Parse(StringView(line.OptionOr("out", "")), io::NativePathStyle(), &path) ||
        !io::WriteFileAtomic(path, text.CStr(), text.Length(), 0644).Ok())
    {
        out::PrintError("embed_text: cannot write the output\n");
        return 2;
    }
    return 0;
}
