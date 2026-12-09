// The compiler the executor's tests run (tests/vsebuild/executor_test.cpp): it writes each `--out` file with the text
// of every `--in` and `--dep` file and the `--flag` values, so a test can see what went into an output.
//
//   fake_compiler --out FILE... [--in FILE...] [--dep FILE...] [--flag TEXT...]
//                 [--depfile FILE]       a Make depfile naming the --dep files (as -MD -MF writes one)
//                 [--show-includes P]    instead, print "P <file>" for each --dep file (as /showIncludes does)
//                 [--log FILE]           append the first --out and a line break (one write: the runs a test counts)
//                 [--print TEXT]         print TEXT and a line break
//                 [--sleep-ms N]         wait N milliseconds before writing anything
//                 [--sleep-ms-file F]    the same, with N read from F: a delay that is no part of the command line
//                 [--fail]               exit 1 after writing the outputs (a compiler that leaves a broken object)
//                 [--modify FILE]        after reading the inputs, append a line to FILE (an edit during the compile)
//                 [--write-if-changed]   leave an output whose text would not change untouched (as a generator does)
#include "containers/array.h"
#include "io/file.h"
#include "lang/initializer_list.h"
#include "io/path.h"
#include "mem/heap_allocator.h"
#include "os/command_line.h"
#include "os/os.h"
#include "string/string.h"

namespace
{

using vse::StringView;
using vse::usize;
using Text = vse::String<vse::HeapAllocator>;

void Say(StringView text)
{
    usize done = 0;
    while (done < text.Length())
    {
        const long n = vse::os::Write(1, text.Data() + done, text.Length() - done);
        if (n <= 0)
        {
            return;
        }
        done += static_cast<usize>(n);
    }
}

bool ToPath(StringView text, vse::io::Path* out)
{
    return vse::io::Path::Parse(text, vse::io::NativePathStyle(), out);
}

bool Read(StringView path, Text* out)
{
    vse::io::Path p;
    return ToPath(path, &p) && vse::io::ReadTextFile(p, out).Ok();
}

bool Write(StringView path, StringView text)
{
    vse::io::Path p;
    return ToPath(path, &p) && vse::io::WriteFile(p, text.Data(), text.Length()).Ok();
}

vse::u64 Number(StringView text)
{
    vse::u64 value = 0;
    for (usize i = 0; i < text.Length() && text[i] >= '0' && text[i] <= '9'; ++i)
    {
        value = value * 10 + static_cast<vse::u64>(text[i] - '0');
    }
    return value;
}

}  // namespace

int main(int argc, char** argv)
{
    const vse::Array<vse::os::CommandLineOption, 13> options = {{
        {"out", true, true},
        {"in", true, true},
        {"dep", true, true},
        {"flag", true, true},
        {"depfile", true},
        {"show-includes", true},
        {"log", true},
        {"print", true},
        {"sleep-ms", true},
        {"sleep-ms-file", true},
        {"fail", false},
        {"write-if-changed", false},
        {"modify", true},
    }};
    const vse::os::CommandLine<vse::HeapAllocator> line(
        vse::HeapAllocator::Default(), argc, argv,
        vse::Span<const vse::os::CommandLineOption>(options.Data(), options.Size()));
    if (!line.Ok() || line.OptionCount("out") == 0)
    {
        Say("fake_compiler: ");
        Say(line.Ok() ? StringView("no --out") : line.Error());
        Say("\n");
        return 64;
    }
    StringView value;
    if (line.TryGetOption("sleep-ms", value))
    {
        vse::os::SleepNanos(Number(value) * 1000000ull);
    }
    if (line.TryGetOption("sleep-ms-file", value))
    {
        Text delay(vse::HeapAllocator::Default());
        if (Read(value, &delay))
        {
            vse::os::SleepNanos(Number(delay) * 1000000ull);
        }
    }
    Text content(vse::HeapAllocator::Default());
    for (const char* kind : {"in", "dep"})
    {
        for (usize i = 0; i < line.OptionCount(kind); ++i)
        {
            Text text(vse::HeapAllocator::Default());
            if (!Read(line.OptionAt(kind, i), &text))
            {
                Say("fake_compiler: cannot read ");
                Say(line.OptionAt(kind, i));
                Say("\n");
                return 1;
            }
            content.Append(text);
        }
    }
    if (line.TryGetOption("modify", value))
    {
        vse::io::Path p;
        vse::io::FilePtr file;
        if (ToPath(value, &p) && vse::io::File::Open(p, vse::io::OpenMode::Append, 0, &file).Ok())
        {
            file->Write("edited\n", 7);
            file->Close();
        }
    }
    for (usize i = 0; i < line.OptionCount("flag"); ++i)
    {
        content.Append("flag ");
        content.Append(line.OptionAt("flag", i));
        content.Append("\n");
    }
    for (usize i = 0; i < line.OptionCount("out"); ++i)
    {
        Text old(vse::HeapAllocator::Default());
        if (line.HasFlag("write-if-changed") && Read(line.OptionAt("out", i), &old) && old == content.View())
        {
            continue;
        }
        if (!Write(line.OptionAt("out", i), content))
        {
            Say("fake_compiler: cannot write ");
            Say(line.OptionAt("out", i));
            Say("\n");
            return 1;
        }
    }
    if (line.TryGetOption("depfile", value))
    {
        Text text(vse::HeapAllocator::Default());
        text.Append(line.OptionAt("out", 0));
        text.Append(":");
        for (usize i = 0; i < line.OptionCount("dep"); ++i)
        {
            text.Append(" \\\n  ");
            text.Append(line.OptionAt("dep", i));
        }
        text.Append("\n");
        Write(value, text);
    }
    if (line.TryGetOption("show-includes", value))
    {
        for (usize i = 0; i < line.OptionCount("dep"); ++i)
        {
            Say(value);
            Say(" ");
            Say(line.OptionAt("dep", i));
            Say("\n");
        }
    }
    if (line.TryGetOption("log", value))
    {
        vse::io::Path p;
        vse::io::FilePtr file;
        Text entry(vse::HeapAllocator::Default());
        entry.Append(line.OptionAt("out", 0));
        entry.Append("\n");
        if (ToPath(value, &p) && vse::io::File::Open(p, vse::io::OpenMode::Append, 0, &file).Ok())
        {
            file->Write(entry.CStr(), entry.Length());
            file->Close();
        }
    }
    if (line.TryGetOption("print", value))
    {
        Say(value);
        Say("\n");
    }
    return line.HasFlag("fail") ? 1 : 0;
}
