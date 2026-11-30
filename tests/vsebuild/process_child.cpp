// The child the os::Process tests start (tests/vsebuild/process_test.cpp). One mode per run:
//
//   process_child exit <code>            exits with <code>
//   process_child both <bytes>           writes <bytes> to standard output and as many to standard error, interleaved
//                                        in 4 KiB pieces (a parent reading one pipe at a time would deadlock)
//   process_child env <name>             prints the variable's value, or `<unset>`
//   process_child exists <file>          prints `yes` or `no`: whether a file relative to the working directory exists
//   process_child echo <args...>         prints each argument on its own line, between brackets
//   process_child sleep <seconds>        sleeps, then exits 0
//   process_child stdin                  prints the number of bytes on standard input (0 when it is empty)
#include "containers/array.h"
#include "cstr/format.h"
#include "io/file_system.h"
#include "io/path.h"
#include "mem/heap_allocator.h"
#include "os/command_line.h"
#include "os/os.h"
#include "string/string.h"

namespace
{

using vse::StringView;
using vse::usize;

void WriteAll(int fd, StringView text)
{
    usize done = 0;
    while (done < text.Length())
    {
        const long n = vse::os::Write(fd, text.Data() + done, text.Length() - done);
        if (n <= 0)
        {
            return;
        }
        done += static_cast<usize>(n);
    }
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
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv);
    if (line.ArgCount() < 1)
    {
        return 64;
    }
    const StringView mode = line.Arg(0);
    const StringView arg = line.ArgCount() > 1 ? line.Arg(1) : StringView("");
    if (mode == "exit")
    {
        return static_cast<int>(Number(arg));
    }
    if (mode == "both")
    {
        vse::String<vse::HeapAllocator> piece(vse::HeapAllocator::Default());
        for (int i = 0; i < 4096; ++i)
        {
            piece.Append('x');
        }
        const vse::u64 total = Number(arg);
        for (vse::u64 done = 0; done < total; done += piece.Length())
        {
            WriteAll(1, piece.View());
            WriteAll(2, piece.View());
        }
        return 0;
    }
    if (mode == "env")
    {
        const usize count = vse::os::EnvironmentCount();
        vse::Array<char, 4096> buffer;
        for (usize i = 0; i < count; ++i)
        {
            usize length = 0;
            if (vse::os::EnvironmentEntry(i, buffer.Data(), buffer.Size(), &length) && length < buffer.Size())
            {
                const StringView entry(buffer.Data(), length);
                if (entry.StartsWith(arg) && entry.Length() > arg.Length() && entry[arg.Length()] == '=')
                {
                    WriteAll(1, entry.Substring(arg.Length() + 1));
                    return 0;
                }
            }
        }
        WriteAll(1, "<unset>");
        return 0;
    }
    if (mode == "exists")
    {
        WriteAll(1, vse::io::Exists(vse::io::Path(arg)) ? StringView("yes") : StringView("no"));
        return 0;
    }
    if (mode == "echo")
    {
        for (usize i = 1; i < line.ArgCount(); ++i)
        {
            WriteAll(1, "[");
            WriteAll(1, line.Arg(i));
            WriteAll(1, "]\n");
        }
        return 0;
    }
    if (mode == "sleep")
    {
        vse::os::SleepNanos(Number(arg) * 1000000000ull);
        return 0;
    }
    if (mode == "stdin")
    {
        vse::Array<char, 256> buffer;
        long total = 0;
        long n = 0;
        while ((n = vse::os::Read(0, buffer.Data(), buffer.Size())) > 0)
        {
            total += n;
        }
        vse::Array<char, 32> text;
        vse::FormatTo(text.Data(), text.Size(), "%ld", total);
        WriteAll(1, text.Data());
        return 0;
    }
    return 64;
}
