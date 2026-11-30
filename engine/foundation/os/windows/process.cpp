// os::Process on Windows: CreateProcessW with a command line quoted by AppendWindowsArgument, only the child's own
// handles inherited (PROC_THREAD_ATTRIBUTE_HANDLE_LIST, so parallel spawns never leak each other's pipes), the child in
// a job object that kills everything it started when the job is ended or closed, output drained from both pipes without
// blocking on either (PeekNamedPipe).
#include "containers/array.h"
#include "lang/utility.h"
#include "os/os.h"
#include "os/process.h"
#include "os/windows/utf16.h"
#include "os/windows/win32.h"

namespace vse::os
{
namespace
{

using WideBuffer = Vector<wchar_t, HeapAllocator>;

bool ToWide(StringView utf8, WideBuffer* out, bool path)
{
    const usize needed = path ? windows::PathToWin32(utf8, nullptr, 0) : windows::Utf8ToUtf16(utf8, nullptr, 0);
    out->Resize(needed + 1);
    const usize written = path ? windows::PathToWin32(utf8, out->Data(), out->Size())
                               : windows::Utf8ToUtf16(utf8, out->Data(), out->Size());
    return written == needed;
}

HANDLE AsHandle(i64 value)
{
    return reinterpret_cast<HANDLE>(static_cast<intptr_t>(value));
}

i64 FromHandle(HANDLE handle)
{
    return static_cast<i64>(reinterpret_cast<intptr_t>(handle));
}

void CloseIfOpen(HANDLE* handle)
{
    if (*handle != nullptr && *handle != INVALID_HANDLE_VALUE)
    {
        ::CloseHandle(*handle);
    }
    *handle = nullptr;
}

SpawnError FromSystem(DWORD code)
{
    switch (code)
    {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_DIRECTORY: return SpawnError::NotFound;
    case ERROR_ACCESS_DENIED: return SpawnError::PermissionDenied;
    case ERROR_TOO_MANY_OPEN_FILES:
    case ERROR_NO_PROC_SLOTS: return SpawnError::TooMany;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY: return SpawnError::OutOfMemory;
    default: return SpawnError::Failed;
    }
}

StringView NameOf(StringView entry)
{
    for (usize i = 1; i < entry.Length(); ++i)  // a name may start with '=' on Windows; the separator is a later one
    {
        if (entry[i] == '=')
        {
            return entry.Substring(0, i);
        }
    }
    return entry;
}

bool SameNameIgnoringCase(StringView a, StringView b)
{
    if (a.Length() != b.Length())
    {
        return false;
    }
    for (usize i = 0; i < a.Length(); ++i)
    {
        char x = a[i];
        char y = b[i];
        x = (x >= 'a' && x <= 'z') ? static_cast<char>(x - 32) : x;
        y = (y >= 'a' && y <= 'z') ? static_cast<char>(y - 32) : y;
        if (x != y)
        {
            return false;
        }
    }
    return true;
}

// An inheritable handle for one of the child's standard streams.
HANDLE OpenForChild(const wchar_t* path, bool write, DWORD disposition)
{
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    return ::CreateFileW(path, write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                         disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
}

HANDLE InheritableCopy(HANDLE handle)
{
    HANDLE copy = nullptr;
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE ||
        !::DuplicateHandle(::GetCurrentProcess(), handle, ::GetCurrentProcess(), &copy, 0, TRUE, DUPLICATE_SAME_ACCESS))
    {
        return nullptr;
    }
    return copy;
}

// After the child has ended normally, closing the job must not end what it left running (POSIX leaves a child's
// children alone too): the kill-on-close limit is lifted. A killed child's job was ended by TerminateJobObject already.
void KeepJobOnClose(void* job)
{
    if (job != nullptr)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        ::SetInformationJobObject(static_cast<HANDLE>(job), JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    }
}

bool IsAbsoluteWindowsPath(StringView p)
{
    return (p.Length() >= 3 && p[1] == ':' && (p[2] == '\\' || p[2] == '/') &&
            ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z'))) ||
           (p.Length() >= 2 && (p[0] == '\\' || p[0] == '/') && (p[1] == '\\' || p[1] == '/'));
}

bool IsRegularFile(StringView path)
{
    WideBuffer path_w;
    if (!ToWide(path, &path_w, true))
    {
        return false;
    }
    const DWORD attributes = ::GetFileAttributesW(path_w.Data());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// The child's PATH: the one the options set, else the parent's.
String<HeapAllocator> ChildPath(const ProcessOptions& options)
{
    for (const StringView o : options.environment)
    {
        if (SameNameIgnoringCase(NameOf(o), "PATH"))
        {
            return String<HeapAllocator>(HeapAllocator::Default(), o.Substring(5));
        }
    }
    if (options.replace_environment)
    {
        return String<HeapAllocator>(HeapAllocator::Default());
    }
    Vector<char, HeapAllocator> buffer;
    buffer.Resize(4096);
    const usize count = EnvironmentCount();
    for (usize i = 0; i < count; ++i)
    {
        usize length = 0;
        if (!EnvironmentEntry(i, buffer.Data(), buffer.Size(), &length))
        {
            continue;
        }
        if (length >= buffer.Size())
        {
            buffer.Resize(length + 1);
            EnvironmentEntry(i, buffer.Data(), buffer.Size(), &length);
        }
        const StringView entry(buffer.Data(), length);
        if (SameNameIgnoringCase(NameOf(entry), "PATH"))
        {
            return String<HeapAllocator>(HeapAllocator::Default(), entry.Substring(5));
        }
    }
    return String<HeapAllocator>(HeapAllocator::Default());
}

// The program to run, as an absolute path when it is searched. A bare name is looked up in the absolute entries of the
// child's PATH only (never the current directory, the empty or relative entries, or the system directories
// CreateProcessW would search first), as given and, without an extension, with `.exe`.
SpawnError ResolveProgram(const ProcessOptions& options, String<HeapAllocator>* program)
{
    const StringView name = options.program;
    bool has_directory = false;
    bool has_extension = false;
    for (usize i = 0; i < name.Length(); ++i)
    {
        const bool separator = name[i] == '/' || name[i] == '\\';
        has_directory = has_directory || separator;
        has_extension = separator ? false : (name[i] == '.' || has_extension);
    }
    if (!options.search_path || has_directory)
    {
        *program = String<HeapAllocator>(HeapAllocator::Default(), name);
        return SpawnError::None;
    }
    const String<HeapAllocator> path = ChildPath(options);
    const StringView list = path.View();
    usize start = 0;
    for (usize i = 0; i <= list.Length(); ++i)
    {
        if (i < list.Length() && list[i] != ';')
        {
            continue;
        }
        StringView dir = list.Substring(start, i - start);
        start = i + 1;
        if (dir.Length() >= 2 && dir[0] == '"' && dir[dir.Length() - 1] == '"')
        {
            dir = dir.Substring(1, dir.Length() - 2);
        }
        if (!IsAbsoluteWindowsPath(dir))
        {
            continue;  // an empty or relative entry would search the current directory
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1 && has_extension)
            {
                break;
            }
            String<HeapAllocator> candidate(HeapAllocator::Default(), dir);
            if (!dir.EndsWith("\\") && !dir.EndsWith("/"))
            {
                candidate.Append('\\');
            }
            candidate.Append(name);
            if (pass == 1)
            {
                candidate.Append(".exe");
            }
            if (IsRegularFile(candidate.View()))
            {
                *program = Move(candidate);
                return SpawnError::None;
            }
        }
    }
    return SpawnError::NotFound;
}

void Decode(DWORD status, ProcessExit* exit)
{
    exit->signaled = false;
    exit->signal = 0;
    exit->code = static_cast<int>(status);
}

}  // namespace

SpawnError Process::Spawn(const ProcessOptions& options, Process* out, int* system_code)
{
    if (system_code != nullptr)
    {
        *system_code = 0;
    }
    const bool bad_file = (options.stdout_to == ProcessOutput::File && options.stdout_file.Length() == 0) ||
                          (options.stderr_to == ProcessOutput::File && options.stderr_file.Length() == 0);
    if (options.program.Length() == 0 || options.stdout_to == ProcessOutput::Stdout || bad_file ||
        Detail_RelativeProgramWithDirectory(options) || Detail_HasEmbeddedNul(options))
    {
        return SpawnError::BadOptions;
    }

    // The program as an absolute path when searched, and never a batch file (Detail_IsWindowsBatchFile).
    String<HeapAllocator> program(HeapAllocator::Default());
    const SpawnError resolved = ResolveProgram(options, &program);
    if (resolved != SpawnError::None)
    {
        return resolved;
    }
    // What Windows will run: the full path as the system folds it. The batch check and CreateProcessW see the same
    // string.
    WideBuffer given_w;
    if (!ToWide(program.View(), &given_w, true))
    {
        return SpawnError::BadOptions;
    }
    WideBuffer full_w;
    full_w.Resize(::GetFullPathNameW(given_w.Data(), 0, nullptr, nullptr) + 1);
    const DWORD full_length = ::GetFullPathNameW(given_w.Data(), static_cast<DWORD>(full_w.Size()), full_w.Data(),
                                                 nullptr);
    if (full_length == 0 || full_length >= full_w.Size())
    {
        return SpawnError::BadOptions;
    }
    Vector<char, HeapAllocator> full_utf8;
    full_utf8.Resize(windows::Utf16ToUtf8(full_w.Data(), full_length, nullptr, 0) + 1);
    const usize utf8_length = windows::Utf16ToUtf8(full_w.Data(), full_length, full_utf8.Data(), full_utf8.Size());
    if (Detail_IsWindowsBatchFile(program.View()) ||
        Detail_IsWindowsBatchFile(StringView(full_utf8.Data(), utf8_length)))
    {
        return SpawnError::BadOptions;
    }

    String<HeapAllocator> command(HeapAllocator::Default());
    AppendWindowsArgument(options.program, &command);
    for (const StringView a : options.arguments)
    {
        AppendWindowsArgument(a, &command);
    }
    WideBuffer command_w;
    WideBuffer cwd_w;
    if (!ToWide(command.View(), &command_w, false) ||
        (options.working_directory.Length() > 0 && !ToWide(options.working_directory, &cwd_w, true)))
    {
        return SpawnError::BadOptions;
    }

    // The environment block: NAME=value entries in UTF-16, each followed by a NUL, the block ended by one more NUL.
    // Each entry is converted on its own, so a value holding any character (a newline included) stays one entry.
    WideBuffer env_w;
    WideBuffer entry_w;
    bool env_ok = true;
    auto add_entry = [&](StringView entry)
    {
        env_ok = env_ok && ToWide(entry, &entry_w, false);
        for (usize k = 0; k + 1 < entry_w.Size(); ++k)  // without the converter's terminator
        {
            env_w.Push(entry_w[k]);
        }
        env_w.Push(L'\0');
    };
    if (!options.replace_environment)
    {
        Vector<char, HeapAllocator> buffer;
        buffer.Resize(512);
        const usize count = EnvironmentCount();
        for (usize i = 0; i < count; ++i)
        {
            usize length = 0;
            if (!EnvironmentEntry(i, buffer.Data(), buffer.Size(), &length))
            {
                continue;
            }
            if (length >= buffer.Size())
            {
                buffer.Resize(length + 1);
                EnvironmentEntry(i, buffer.Data(), buffer.Size(), &length);
            }
            const StringView entry(buffer.Data(), length);
            bool overridden = false;
            for (const StringView o : options.environment)
            {
                overridden = overridden || SameNameIgnoringCase(NameOf(o), NameOf(entry));
            }
            if (!overridden)
            {
                add_entry(entry);
            }
        }
    }
    for (const StringView o : options.environment)
    {
        add_entry(o);
    }
    if (!env_ok)
    {
        return SpawnError::BadOptions;
    }
    if (env_w.Size() == 0)
    {
        env_w.Push(L'\0');  // an empty block is two NULs
    }
    env_w.Push(L'\0');  // the block's final terminator

    HANDLE out_read = nullptr;
    HANDLE out_write = nullptr;
    HANDLE err_read = nullptr;
    HANDLE err_write = nullptr;
    HANDLE child_in = nullptr;
    HANDLE child_out = nullptr;
    HANDLE child_err = nullptr;
    HANDLE job = nullptr;
    LPPROC_THREAD_ATTRIBUTE_LIST attributes = nullptr;
    Vector<u8, HeapAllocator> attribute_storage;
    auto fail = [&](DWORD code) -> SpawnError
    {
        // A child's stream may be the same handle as a pipe's write end or the other stream: close each distinct handle
        // once, deciding before any of them is nulled.
        Array<HANDLE, 7> all{{out_read, out_write, err_read, err_write, child_in, child_out, child_err}};
        for (usize i = 0; i < all.Size(); ++i)
        {
            bool seen = false;
            for (usize k = 0; k < i; ++k)
            {
                seen = seen || all[k] == all[i];
            }
            if (!seen)
            {
                CloseIfOpen(&all[i]);
            }
        }
        CloseIfOpen(&job);
        if (attributes != nullptr)
        {
            ::DeleteProcThreadAttributeList(attributes);
        }
        if (system_code != nullptr)
        {
            *system_code = static_cast<int>(code);
        }
        return FromSystem(code);
    };

    // Each stream: the parent's read end is not inheritable; the child's end is, and only it is in the handle list.
    auto make_stream = [&](ProcessOutput to, StringView file, HANDLE* read_end, HANDLE* write_end,
                           HANDLE* child) -> bool
    {
        switch (to)
        {
        case ProcessOutput::Inherit:
            *child = InheritableCopy(::GetStdHandle(
                to == ProcessOutput::Inherit && child == &child_err ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE));
            if (*child == nullptr)
            {
                *child = OpenForChild(L"NUL", true, OPEN_EXISTING);  // no console: discard
            }
            return *child != INVALID_HANDLE_VALUE;
        case ProcessOutput::Pipe:
        {
            SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
            if (!::CreatePipe(read_end, write_end, &sa, 0) ||
                !::SetHandleInformation(*read_end, HANDLE_FLAG_INHERIT, 0))
            {
                return false;
            }
            *child = *write_end;
            return true;
        }
        case ProcessOutput::Null:
            *child = OpenForChild(L"NUL", true, OPEN_EXISTING);
            return *child != INVALID_HANDLE_VALUE;
        case ProcessOutput::File:
        {
            WideBuffer path_w;
            if (!ToWide(file, &path_w, true))
            {
                return false;
            }
            *child = OpenForChild(path_w.Data(), true, CREATE_ALWAYS);
            return *child != INVALID_HANDLE_VALUE;
        }
        case ProcessOutput::Stdout: *child = child_out; return *child != nullptr;
        }
        return false;
    };
    child_in = OpenForChild(L"NUL", false, OPEN_EXISTING);
    if (child_in == INVALID_HANDLE_VALUE ||
        !make_stream(options.stdout_to, options.stdout_file, &out_read, &out_write, &child_out) ||
        !make_stream(options.stderr_to, options.stderr_file, &err_read, &err_write, &child_err))
    {
        return fail(::GetLastError());
    }

    // Inherit exactly the child's three handles (two when standard error joins standard output).
    Array<HANDLE, 3> inherit{{child_in, child_out, child_err}};
    const DWORD inherit_count = child_err == child_out ? 2 : 3;
    SIZE_T size = 0;
    ::InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    attribute_storage.Resize(size);
    attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.Data());
    if (!::InitializeProcThreadAttributeList(attributes, 1, 0, &size))
    {
        attributes = nullptr;
        return fail(::GetLastError());
    }
    if (!::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit.Data(),
                                     inherit_count * sizeof(HANDLE), nullptr, nullptr))
    {
        return fail(::GetLastError());
    }

    // A job that ends everything the child starts when it is terminated or its last handle closes.
    job = ::CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job == nullptr || !::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
    {
        return fail(::GetLastError());
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = child_in;
    startup.StartupInfo.hStdOutput = child_out;
    startup.StartupInfo.hStdError = child_err;
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION info{};
    const BOOL created = ::CreateProcessW(full_w.Data(), command_w.Data(), nullptr, nullptr, TRUE,
                                          CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                                          env_w.Data(), options.working_directory.Length() > 0 ? cwd_w.Data() : nullptr,
                                          &startup.StartupInfo, &info);
    if (!created)
    {
        return fail(::GetLastError());
    }
    if (!::AssignProcessToJobObject(job, info.hProcess))
    {
        const DWORD code = ::GetLastError();
        ::TerminateProcess(info.hProcess, 1);
        ::CloseHandle(info.hThread);
        ::CloseHandle(info.hProcess);
        return fail(code);
    }
    ::ResumeThread(info.hThread);
    ::CloseHandle(info.hThread);
    ::DeleteProcThreadAttributeList(attributes);
    attributes = nullptr;
    // The child has its handles; the parent keeps only the read ends.
    CloseIfOpen(&child_in);
    if (child_err != child_out)
    {
        CloseIfOpen(&child_err);
    }
    CloseIfOpen(&child_out);
    out_write = nullptr;
    err_write = nullptr;
    out->Release();
    out->id_ = info.dwProcessId;
    out->handle_ = info.hProcess;
    out->job_ = job;
    out->out_pipe_ = out_read != nullptr ? FromHandle(out_read) : -1;
    out->err_pipe_ = err_read != nullptr ? FromHandle(err_read) : -1;
    out->reaped_ = false;
    return SpawnError::None;
}

bool Process::CollectOutput(Vector<u8, HeapAllocator>* out, Vector<u8, HeapAllocator>* err)
{
    Array<u8, 16384> buffer;
    bool ok = true;
    while (out_pipe_ >= 0 || err_pipe_ >= 0)
    {
        bool read_any = false;
        for (int which = 0; which < 2; ++which)
        {
            i64& pipe = which == 0 ? out_pipe_ : err_pipe_;
            if (pipe < 0)
            {
                continue;
            }
            Vector<u8, HeapAllocator>* sink = which == 0 ? out : err;
            DWORD available = 0;
            if (!::PeekNamedPipe(AsHandle(pipe), nullptr, 0, nullptr, &available, nullptr))
            {
                // ERROR_BROKEN_PIPE: the child closed its end and everything was read.
                ok = ok && ::GetLastError() == ERROR_BROKEN_PIPE;
                HANDLE h = AsHandle(pipe);
                CloseIfOpen(&h);
                pipe = -1;
                continue;
            }
            if (available == 0)
            {
                continue;
            }
            DWORD n = 0;
            const DWORD want = available < buffer.Size() ? available : static_cast<DWORD>(buffer.Size());
            if (!::ReadFile(AsHandle(pipe), buffer.Data(), want, &n, nullptr))
            {
                // A failed read ends this stream (a broken pipe is the normal end).
                ok = ok && ::GetLastError() == ERROR_BROKEN_PIPE;
                HANDLE h = AsHandle(pipe);
                CloseIfOpen(&h);
                pipe = -1;
                continue;
            }
            if (n > 0)
            {
                read_any = true;
                if (sink != nullptr)
                {
                    sink->Append(buffer.Data(), n);
                }
            }
        }
        if (!read_any && (out_pipe_ >= 0 || err_pipe_ >= 0))
        {
            ::Sleep(1);  // nothing to read on either pipe yet
        }
    }
    return ok;
}

bool Process::Wait(ProcessExit* exit)
{
    if (!IsRunning())
    {
        return false;
    }
    if (::WaitForSingleObject(static_cast<HANDLE>(handle_), INFINITE) != WAIT_OBJECT_0)
    {
        return false;
    }
    DWORD status = 0;
    if (!::GetExitCodeProcess(static_cast<HANDLE>(handle_), &status))
    {
        return false;
    }
    Decode(status, exit);
    reaped_ = true;
    KeepJobOnClose(job_);
    return true;
}

bool Process::TryWait(bool* ended, ProcessExit* exit)
{
    *ended = false;
    if (!IsRunning())
    {
        return false;
    }
    const DWORD state = ::WaitForSingleObject(static_cast<HANDLE>(handle_), 0);
    if (state == WAIT_TIMEOUT)
    {
        return true;
    }
    DWORD status = 0;
    if (state != WAIT_OBJECT_0 || !::GetExitCodeProcess(static_cast<HANDLE>(handle_), &status))
    {
        return false;
    }
    Decode(status, exit);
    reaped_ = true;
    KeepJobOnClose(job_);
    *ended = true;
    return true;
}

bool Process::Kill()
{
    if (!IsRunning())
    {
        return false;
    }
    return (job_ != nullptr && ::TerminateJobObject(static_cast<HANDLE>(job_), 1)) ||
           ::TerminateProcess(static_cast<HANDLE>(handle_), 1);
}

void Process::Reset()
{
    HANDLE out = out_pipe_ >= 0 ? AsHandle(out_pipe_) : nullptr;
    HANDLE err = err_pipe_ >= 0 ? AsHandle(err_pipe_) : nullptr;
    HANDLE process = static_cast<HANDLE>(handle_);
    HANDLE job = static_cast<HANDLE>(job_);
    CloseIfOpen(&out);
    CloseIfOpen(&err);
    CloseIfOpen(&process);
    CloseIfOpen(&job);  // kill-on-close: anything still in the job ends here
    out_pipe_ = -1;
    err_pipe_ = -1;
    handle_ = nullptr;
    job_ = nullptr;
    id_ = 0;
    reaped_ = true;
}

}  // namespace vse::os
