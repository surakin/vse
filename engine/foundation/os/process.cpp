#include "os/process.h"

#include "containers/array.h"
#include "lang/utility.h"

// What every platform shares: names, the Windows quoting rules (tested everywhere), moving and destroying. The rest is
// in os/posix/posix_process.cpp and os/windows/process.cpp.
namespace vse::os
{

const char* SpawnErrorName(SpawnError error)
{
    switch (error)
    {
    case SpawnError::None: return "none";
    case SpawnError::NotFound: return "not_found";
    case SpawnError::PermissionDenied: return "permission_denied";
    case SpawnError::TooMany: return "too_many";
    case SpawnError::OutOfMemory: return "out_of_memory";
    case SpawnError::BadOptions: return "bad_options";
    case SpawnError::Failed: return "failed";
    }
    return "failed";
}

bool Detail_RelativeProgramWithDirectory(const ProcessOptions& options)
{
    const StringView p = options.program;
    if (options.working_directory.Length() == 0 || p.Length() == 0)
    {
        return false;
    }
    bool has_directory = false;
    for (usize i = 0; i < p.Length(); ++i)
    {
        has_directory = has_directory || p[i] == '/' || p[i] == '\\';
    }
    const bool absolute = p[0] == '/' || p[0] == '\\' ||
                          (p.Length() >= 3 && p[1] == ':' && (p[2] == '\\' || p[2] == '/') &&
                           ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')));
    return has_directory && !absolute;
}

bool Detail_IsWindowsBatchFile(StringView path)
{
    // The name Windows would run: `.` and `..` segments folded (`run.bat\.`, `run.bat\x\..`), then the trailing dots
    // and blanks of that name dropped, as Windows does.
    Array<StringView, 64> segments;
    usize count = 0;
    usize start = 0;
    for (usize i = 0; i <= path.Length(); ++i)
    {
        if (i < path.Length() && path[i] != '\\' && path[i] != '/')
        {
            continue;
        }
        const StringView segment = path.Substring(start, i - start);
        start = i + 1;
        if (segment.Length() == 0 || segment == ".")
        {
            continue;
        }
        if (segment == "..")
        {
            count = count > 0 ? count - 1 : 0;
            continue;
        }
        if (count == segments.Size())
        {
            return true;  // deeper than any real program path: refuse rather than guess
        }
        segments[count++] = segment;
    }
    if (count == 0)
    {
        return false;
    }
    StringView name = segments[count - 1];
    while (name.Length() > 0 && (name[name.Length() - 1] == '.' || name[name.Length() - 1] == ' '))
    {
        name = name.Substring(0, name.Length() - 1);
    }
    if (name.Length() < 4 || name[name.Length() - 4] != '.')
    {
        return false;
    }
    Array<char, 3> ext;
    for (usize i = 0; i < 3; ++i)
    {
        const char c = name[name.Length() - 3 + i];
        ext[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    }
    return (ext[0] == 'b' && ext[1] == 'a' && ext[2] == 't') || (ext[0] == 'c' && ext[1] == 'm' && ext[2] == 'd');
}

bool Detail_HasEmbeddedNul(const ProcessOptions& options)
{
    auto has_nul = [](StringView text)
    {
        for (usize i = 0; i < text.Length(); ++i)
        {
            if (text[i] == '\0')
            {
                return true;
            }
        }
        return false;
    };
    bool found = has_nul(options.program) || has_nul(options.working_directory) || has_nul(options.stdout_file) ||
                 has_nul(options.stderr_file);
    for (const StringView a : options.arguments)
    {
        found = found || has_nul(a);
    }
    for (const StringView e : options.environment)
    {
        found = found || has_nul(e);
    }
    return found;
}

void AppendWindowsArgument(StringView argument, String<HeapAllocator>* command_line)
{
    if (command_line->Length() > 0)
    {
        command_line->Append(' ');
    }
    bool needs_quotes = argument.Length() == 0;
    for (usize i = 0; i < argument.Length() && !needs_quotes; ++i)
    {
        const char c = argument[i];
        needs_quotes = c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '"';
    }
    if (!needs_quotes)
    {
        command_line->Append(argument);
        return;
    }
    command_line->Append('"');
    usize backslashes = 0;
    for (usize i = 0; i < argument.Length(); ++i)
    {
        const char c = argument[i];
        if (c == '\\')
        {
            ++backslashes;
            continue;
        }
        // Backslashes are literal unless a quote follows: then each one is doubled and the quote escaped.
        const usize copies = c == '"' ? backslashes * 2 + 1 : backslashes;
        for (usize k = 0; k < copies; ++k)
        {
            command_line->Append('\\');
        }
        backslashes = 0;
        command_line->Append(c);
    }
    // Before the closing quote, trailing backslashes are doubled so they do not escape it.
    for (usize k = 0; k < backslashes * 2; ++k)
    {
        command_line->Append('\\');
    }
    command_line->Append('"');
}

Process::Process(Process&& other) noexcept
    : id_(other.id_), handle_(other.handle_), job_(other.job_), out_pipe_(other.out_pipe_), err_pipe_(other.err_pipe_),
      reaped_(other.reaped_)
{
    other.id_ = 0;
    other.handle_ = nullptr;
    other.job_ = nullptr;
    other.out_pipe_ = -1;
    other.err_pipe_ = -1;
    other.reaped_ = true;
}

Process& Process::operator=(Process&& other) noexcept
{
    if (this != &other)
    {
        Release();
        id_ = other.id_;
        handle_ = other.handle_;
        job_ = other.job_;
        out_pipe_ = other.out_pipe_;
        err_pipe_ = other.err_pipe_;
        reaped_ = other.reaped_;
        other.id_ = 0;
        other.handle_ = nullptr;
        other.job_ = nullptr;
        other.out_pipe_ = -1;
        other.err_pipe_ = -1;
        other.reaped_ = true;
    }
    return *this;
}

Process::~Process()
{
    Release();
}

void Process::Release()
{
    if (IsRunning())
    {
        Kill();
        ProcessExit ended;
        Wait(&ended);
    }
    Reset();
}

bool Process::IsRunning() const
{
    return id_ != 0 && !reaped_;
}

}  // namespace vse::os
