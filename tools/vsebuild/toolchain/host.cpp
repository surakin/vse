#include "toolchain/host.h"

#include "build_defs.h"
#include "containers/array.h"
#include "io/directory.h"
#include "io/file.h"
#include "io/file_system.h"
#include "io/path.h"
#include "os/console.h"
#include "os/os.h"
#include "os/process.h"
#include "string/string.h"
#include "sync/thread.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

bool ToPath(StringView text, vse::io::Path* out)
{
    return text.Length() > 0 && vse::io::Path::Parse(text, vse::io::NativePathStyle(), out);
}

bool IsAbsolute(StringView path, bool windows)
{
    if (windows)
    {
        return path.Length() >= 3 && path[1] == ':' && (path[2] == '/' || path[2] == '\\');
    }
    return path.Length() > 0 && path[0] == '/';
}

}  // namespace

Text NormalizePath(StringView path)
{
    Text out = MakeText("");
    for (usize i = 0; i < path.Length(); ++i)
    {
        out.Append(path[i] == '\\' ? '/' : path[i]);
    }
    // Drop trailing separators, but keep a root's own (`/`, `C:/`).
    while (out.Length() > 1 && out.View()[out.Length() - 1] == '/' && !(out.Length() == 3 && out.View()[1] == ':'))
    {
        Text shorter = MakeText(out.View().Substring(0, out.Length() - 1));
        out = vse::Move(shorter);
    }
    return out;
}

Text JoinPath(StringView a, StringView b)
{
    Text out = MakeText(a);
    if (a.Length() > 0 && a[a.Length() - 1] != '/')
    {
        out.Append('/');
    }
    out.Append(b);
    return out;
}

bool FindInPath(const DiscoveryHost& host, StringView name, Text* out)
{
    const bool windows = host.HostPlatform() == Platform::Windows;
    Text path_variable = MakeText("");
    if (!host.GetEnvironment("PATH", &path_variable))
    {
        return false;
    }
    Text file_name = MakeText(name);
    if (windows && name.LastIndexOf('.') == name.Length())
    {
        file_name.Append(".exe");
    }
    const char separator = windows ? ';' : ':';
    const StringView all = path_variable.View();
    usize start = 0;
    while (start <= all.Length())
    {
        usize end = start;
        while (end < all.Length() && all[end] != separator)
        {
            ++end;
        }
        const StringView entry = all.Substring(start, end - start);
        // An empty entry means the current directory on POSIX, and a relative one depends on where the tool runs: the
        // compiler a tree is configured with must not, so only absolute entries count (on every platform).
        if (IsAbsolute(entry, windows))
        {
            Text candidate = JoinPath(NormalizePath(entry), file_name);
            if (host.FileExists(candidate))
            {
                *out = vse::Move(candidate);
                return true;
            }
        }
        start = end + 1;
    }
    return false;
}

Platform SystemHost::HostPlatform() const
{
#if ENGINE_PLATFORM_WINDOWS
    return Platform::Windows;
#elif ENGINE_PLATFORM_MACOS
    return Platform::Macos;
#else
    return Platform::Linux;
#endif
}

bool SystemHost::HostRunsArm64()
{
#if ENGINE_ARCH_ARM64
    return true;
#elif ENGINE_PLATFORM_MACOS
    // An x86-64 tool runs under Rosetta 2 on Apple silicon: ask the machine, not the tool's own processor.
    RunResult result;
    const vse::Array<StringView, 2> arguments = {"-n", "hw.optional.arm64"};
    return Run("/usr/sbin/sysctl", vse::Span<const StringView>(arguments.Data(), arguments.Size()), 5000, &result) &&
           result.exit_code == 0 && result.output.View().StartsWith("1");
#else
    return false;
#endif
}

bool SystemHost::GetEnvironment(StringView name, Text* out) const
{
    const Text name_text = MakeText(name);
    const char* value = vse::os::GetEnvironment(name_text.CStr());
    if (value == nullptr || value[0] == '\0')
    {
        return false;
    }
    *out = MakeText(StringView(value));
    return true;
}

bool SystemHost::HasEnvironment(StringView name) const
{
    const Text name_text = MakeText(name);
    return vse::os::GetEnvironment(name_text.CStr()) != nullptr;
}

bool SystemHost::RemoveTree(StringView path)
{
    vse::io::Path p;
    if (!ToPath(path, &p))
    {
        return false;
    }
    if (!DirectoryExists(path))
    {
        return !FileExists(path);
    }
    return vse::io::RemoveAll(p).Ok();
}

bool SystemHost::FileExists(StringView path) const
{
    vse::io::Path p;
    return ToPath(path, &p) && vse::io::IsFile(p);
}

bool SystemHost::DirectoryExists(StringView path) const
{
    vse::io::Path p;
    return ToPath(path, &p) && vse::io::IsDirectory(p);
}

bool SystemHost::ListDirectory(StringView path, List<Text>* names) const
{
    vse::io::Path p;
    vse::Vector<vse::io::DirectoryItem> items;
    if (!ToPath(path, &p) || !vse::io::ListDirectory(p, true, &items).Ok())
    {
        return false;
    }
    names->Clear();
    for (const vse::io::DirectoryItem& item : items)
    {
        names->Push(MakeText(item.name.View()));
    }
    return true;
}

bool SystemHost::ReadTextFile(StringView path, Text* out) const
{
    vse::io::Path p;
    List<vse::u8> bytes;
    if (!ToPath(path, &p) || !vse::io::ReadFile(p, &bytes).Ok())
    {
        return false;
    }
    *out = MakeText(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
    return true;
}

bool SystemHost::WriteTextFile(StringView path, StringView text)
{
    vse::io::Path p;
    if (!ToPath(path, &p))
    {
        return false;
    }
    const vse::io::Path parent = p.Parent();
    if (parent.View().Length() > 0 && !vse::io::CreateDirectories(parent).Ok())
    {
        return false;
    }
    return vse::io::WriteFileAtomic(p, text.Data(), text.Length(), 0644).Ok();
}

bool SystemHost::Run(StringView program, vse::Span<const StringView> arguments, vse::u32 timeout_ms, RunResult* out)
{
    vse::os::ProcessOptions options;
    options.program = program;
    options.search_path = program.IndexOf('/') == program.Length() && program.IndexOf('\\') == program.Length();
    options.arguments = arguments;
    options.stdout_to = vse::os::ProcessOutput::Pipe;
    options.stderr_to = vse::os::ProcessOutput::Stdout;
    vse::os::Process process;
    out->started = false;
    out->exit_code = -1;
    out->timed_out = false;
    out->output.Clear();
    // With a timeout the output goes to a file, so the wait can stop when the time is up (a pipe is read until the
    // program closes it).
    const Text output_file = JoinPath(scratch_, "run-output.txt");
    const bool timed = timeout_ms > 0 && scratch_.Length() > 0 && WriteTextFile(output_file, "");
    if (timed)
    {
        options.stdout_to = vse::os::ProcessOutput::File;
        options.stdout_file = output_file;
    }
    if (vse::os::Process::Spawn(options, &process) != vse::os::SpawnError::None)
    {
        return false;
    }
    out->started = true;
    if (timed)
    {
        const vse::u64 deadline = vse::os::MonotonicTimeNanos() + vse::u64(timeout_ms) * 1000000ull;
        vse::os::ProcessExit exit;
        bool ended = false;
        for (;;)
        {
            if (!process.TryWait(&ended, &exit))
            {
                // The wait itself failed: the program is ended here, not left running without its timeout.
                process.Kill();
                process.Wait(&exit);
                return true;  // started, how it ended unknown: exit_code stays -1
            }
            if (ended)
            {
                break;
            }
            if (vse::os::MonotonicTimeNanos() >= deadline)
            {
                process.Kill();
                process.Wait(&exit);
                out->timed_out = true;
                return true;
            }
            vse::ThisThread::SleepForMilliseconds(5);
        }
        if (!ReadTextFile(output_file, &out->output))
        {
            return true;  // started, but how it ended or what it printed is unknown: exit_code stays -1
        }
        out->exit_code = exit.signaled ? -1 : exit.code;
        return true;
    }
    vse::Vector<vse::u8, vse::HeapAllocator> bytes;
    const bool collected = process.CollectOutput(&bytes, nullptr);
    vse::os::ProcessExit exit;
    if (!process.Wait(&exit) || !collected)
    {
        return true;  // started, but what it printed or how it ended is unknown: exit_code stays -1
    }
    out->output.Append(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
    out->exit_code = exit.signaled ? -1 : exit.code;
    return true;
}

bool SystemHost::FileStamp(StringView path, Text* out) const
{
    vse::io::Path p;
    vse::io::FileInfo info;
    if (!ToPath(path, &p) || !vse::io::Stat(p, &info).Ok())
    {
        return false;
    }
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.AppendUInt(info.size).Append(' ').AppendInt(info.modified_unix_ns);
    *out = MakeText(b.View());
    return true;
}

bool SystemHost::ReadRegistry(StringView key, StringView value, Text* out) const
{
    return ReadWindowsRegistryString(key, value, out);
}

#if !ENGINE_PLATFORM_WINDOWS
bool ReadWindowsRegistryString(StringView, StringView, Text*)
{
    return false;
}
#endif

}  // namespace vsebuild
