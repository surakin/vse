// os::Process on Linux and macOS: posix_spawn with file actions, the child in its own process group, the parent's pipe
// ends never inherited by another child (pipe2 with close-on-exec on Linux; POSIX_SPAWN_CLOEXEC_DEFAULT on macOS, which
// has no pipe2), output collected with poll so neither pipe fills while the other is read.
#include "build_defs.h"
#include "containers/array.h"
#include "os/last_error.h"
#include "os/os.h"
#include "os/process.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace vse::os
{
namespace
{

// The C strings posix_spawn needs, kept alive in one owner for the call.
struct CStrings
{
    Vector<String<HeapAllocator>, HeapAllocator> owned;
    Vector<char*, HeapAllocator> pointers;

    void Add(StringView text) { owned.Push(String<HeapAllocator>(HeapAllocator::Default(), text)); }

    // The null-terminated pointer array (valid while `owned` is not changed).
    char** Finish()
    {
        pointers.Clear();
        for (String<HeapAllocator>& s : owned)
        {
            pointers.Push(const_cast<char*>(s.CStr()));
        }
        pointers.Push(nullptr);
        return pointers.Data();
    }
};

StringView NameOf(StringView entry)
{
    for (usize i = 0; i < entry.Length(); ++i)
    {
        if (entry[i] == '=')
        {
            return entry.Substring(0, i);
        }
    }
    return entry;
}

SpawnError FromErrno(int code)
{
    switch (code)
    {
    case ENOENT:
    case ENOTDIR: return SpawnError::NotFound;
    case EACCES:
    case EPERM: return SpawnError::PermissionDenied;
    case EAGAIN:
    case EMFILE:
    case ENFILE: return SpawnError::TooMany;
    case ENOMEM: return SpawnError::OutOfMemory;
    default: return SpawnError::Failed;
    }
}

// A pipe whose two ends are closed in every child (and on exec), so no other child inherits them.
bool MakePipe(Array<int, 2>* ends)
{
#if ENGINE_PLATFORM_LINUX
    return ::pipe2(ends->Data(), O_CLOEXEC) == 0;
#else
    // macOS has no pipe2: the window between pipe and fcntl is closed by POSIX_SPAWN_CLOEXEC_DEFAULT on every spawn.
    if (::pipe(ends->Data()) != 0)
    {
        return false;
    }
    ::fcntl((*ends)[0], F_SETFD, FD_CLOEXEC);
    ::fcntl((*ends)[1], F_SETFD, FD_CLOEXEC);
    return true;
#endif
}

void CloseIfOpen(int* fd)
{
    if (*fd >= 0)
    {
        ::close(*fd);
        *fd = -1;
    }
}

// Runs the spawned program in `directory`. Linux has posix_spawn_file_actions_addchdir_np. macOS 26 deprecates that
// name for posix_spawn_file_actions_addchdir, which older macOS does not have (the deployment target is older), so
// macOS looks both up at run time and calls the one that exists; neither name is spelled in a call there.
int AddChdir(posix_spawn_file_actions_t* actions, const char* directory)
{
#if ENGINE_PLATFORM_MACOS
    using AddChdirFunction = int (*)(posix_spawn_file_actions_t*, const char*);
    void* symbol = ::dlsym(RTLD_DEFAULT, "posix_spawn_file_actions_addchdir");
    if (symbol == nullptr)
    {
        symbol = ::dlsym(RTLD_DEFAULT, "posix_spawn_file_actions_addchdir_np");
    }
    if (symbol == nullptr)
    {
        return ENOSYS;
    }
    return reinterpret_cast<AddChdirFunction>(symbol)(actions, directory);
#else
    return ::posix_spawn_file_actions_addchdir_np(actions, directory);
#endif
}

// What the child's descriptor `target` (1 or 2) gets; `write_end` receives a pipe's write end to close after the spawn.
// Returns the posix_spawn call's error number (0 when it worked); these calls return it rather than set errno.
int AddOutput(posix_spawn_file_actions_t* actions, int target, ProcessOutput to, StringView file,
              const Array<int, 2>& pipe_ends, CStrings* strings)
{
    switch (to)
    {
    case ProcessOutput::Inherit:
        // With POSIX_SPAWN_CLOEXEC_DEFAULT (macOS) even 0-2 would be closed: inherit it explicitly.
#if ENGINE_PLATFORM_MACOS
        return ::posix_spawn_file_actions_addinherit_np(actions, target);
#else
        return 0;
#endif
    case ProcessOutput::Pipe: return ::posix_spawn_file_actions_adddup2(actions, pipe_ends[1], target);
    case ProcessOutput::Null: return ::posix_spawn_file_actions_addopen(actions, target, "/dev/null", O_WRONLY, 0);
    case ProcessOutput::File:
    {
        strings->Add(file);
        const char* path = strings->owned[strings->owned.Size() - 1].CStr();
        return ::posix_spawn_file_actions_addopen(actions, target, path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    }
    case ProcessOutput::Stdout: return target == 2 ? ::posix_spawn_file_actions_adddup2(actions, 1, 2) : EINVAL;
    }
    return EINVAL;
}

void Decode(int status, ProcessExit* exit)
{
    if (WIFSIGNALED(status))
    {
        exit->signaled = true;
        exit->signal = WTERMSIG(status);
        exit->code = 128 + exit->signal;
    }
    else
    {
        exit->signaled = false;
        exit->signal = 0;
        exit->code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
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

    CStrings argv;
    argv.Add(options.program);
    for (const StringView a : options.arguments)
    {
        argv.Add(a);
    }
    CStrings envp;
    if (!options.replace_environment)
    {
        Vector<char, HeapAllocator> entry_buffer;
        entry_buffer.Resize(256);
        const usize count = EnvironmentCount();
        for (usize i = 0; i < count; ++i)
        {
            usize length = 0;
            if (!EnvironmentEntry(i, entry_buffer.Data(), entry_buffer.Size(), &length))
            {
                continue;
            }
            if (length >= entry_buffer.Size())
            {
                entry_buffer.Resize(length + 1);
                EnvironmentEntry(i, entry_buffer.Data(), entry_buffer.Size(), &length);
            }
            const StringView entry(entry_buffer.Data(), length);
            bool overridden = false;
            for (const StringView o : options.environment)
            {
                overridden = overridden || NameOf(o) == NameOf(entry);
            }
            if (!overridden)
            {
                envp.Add(entry);
            }
        }
    }
    for (const StringView o : options.environment)
    {
        envp.Add(o);
    }
    CStrings other;          // the working directory and output file paths, alive for the call
    other.owned.Reserve(4);  // AddOutput keeps pointers into it: no reallocation while they are in use

    Array<int, 2> out_pipe{{-1, -1}};
    Array<int, 2> err_pipe{{-1, -1}};
    auto fail = [&](int code) -> SpawnError
    {
        CloseIfOpen(&out_pipe[0]);
        CloseIfOpen(&out_pipe[1]);
        CloseIfOpen(&err_pipe[0]);
        CloseIfOpen(&err_pipe[1]);
        if (system_code != nullptr)
        {
            *system_code = code;
        }
        return FromErrno(code);
    };
    if ((options.stdout_to == ProcessOutput::Pipe && !MakePipe(&out_pipe)) ||
        (options.stderr_to == ProcessOutput::Pipe && !MakePipe(&err_pipe)))
    {
        return fail(os::LastError());
    }

    // posix_spawn and its setup calls return an error number and leave errno alone: keep the first nonzero one.
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    int code = ::posix_spawn_file_actions_init(&actions);
    if (code != 0)
    {
        return fail(code);
    }
    code = ::posix_spawnattr_init(&attr);
    if (code != 0)
    {
        ::posix_spawn_file_actions_destroy(&actions);
        return fail(code);
    }
    auto step = [&code](int result)
    {
        if (code == 0)
        {
            code = result;
        }
    };
    step(::posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0));
    step(AddOutput(&actions, 1, options.stdout_to, options.stdout_file, out_pipe, &other));
    step(AddOutput(&actions, 2, options.stderr_to, options.stderr_file, err_pipe, &other));
    if (options.working_directory.Length() > 0)
    {
        other.Add(options.working_directory);
        step(AddChdir(&actions, other.owned[other.owned.Size() - 1].CStr()));
    }
    // Its own process group (so Kill reaches what it starts), default signal handling, nothing blocked.
    sigset_t all;
    sigset_t none;
    sigfillset(&all);
    sigdelset(&all, SIGKILL);
    sigdelset(&all, SIGSTOP);
    sigemptyset(&none);
    short flags = POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK;
#if ENGINE_PLATFORM_MACOS
    flags = static_cast<short>(flags | POSIX_SPAWN_CLOEXEC_DEFAULT);
#endif
    step(::posix_spawnattr_setpgroup(&attr, 0));
    step(::posix_spawnattr_setsigdefault(&attr, &all));
    step(::posix_spawnattr_setsigmask(&attr, &none));
    step(::posix_spawnattr_setflags(&attr, flags));
    pid_t pid = 0;
    if (code == 0)
    {
        char** child_argv = argv.Finish();
        char** child_envp = envp.Finish();
        code = options.search_path ? ::posix_spawnp(&pid, child_argv[0], &actions, &attr, child_argv, child_envp)
                                   : ::posix_spawn(&pid, child_argv[0], &actions, &attr, child_argv, child_envp);
    }
    ::posix_spawn_file_actions_destroy(&actions);
    ::posix_spawnattr_destroy(&attr);
    if (code != 0)
    {
        return fail(code);
    }
    // The child has its copies of the write ends.
    CloseIfOpen(&out_pipe[1]);
    CloseIfOpen(&err_pipe[1]);
    out->Release();
    out->id_ = static_cast<u64>(pid);
    out->out_pipe_ = out_pipe[0];
    out->err_pipe_ = err_pipe[0];
    out->reaped_ = false;
    return SpawnError::None;
}

bool Process::CollectOutput(Vector<u8, HeapAllocator>* out, Vector<u8, HeapAllocator>* err)
{
    Array<u8, 16384> buffer;
    bool ok = true;
    while (out_pipe_ >= 0 || err_pipe_ >= 0)
    {
        Array<pollfd, 2> fds;
        nfds_t count = 0;
        if (out_pipe_ >= 0)
        {
            fds[count++] = pollfd{static_cast<int>(out_pipe_), POLLIN, 0};
        }
        if (err_pipe_ >= 0)
        {
            fds[count++] = pollfd{static_cast<int>(err_pipe_), POLLIN, 0};
        }
        const int ready = ::poll(fds.Data(), count, -1);
        if (ready < 0)
        {
            if (os::LastError() == EINTR)
            {
                continue;
            }
            return false;
        }
        for (nfds_t i = 0; i < count; ++i)
        {
            if (fds[i].revents == 0)
            {
                continue;
            }
            const bool is_out = fds[i].fd == out_pipe_;
            const ssize_t n = ::read(fds[i].fd, buffer.Data(), buffer.Size());
            if (n < 0 && os::LastError() == EINTR)
            {
                continue;
            }
            Vector<u8, HeapAllocator>* sink = is_out ? out : err;
            if (n > 0)
            {
                if (sink != nullptr)
                {
                    sink->Append(buffer.Data(), static_cast<usize>(n));
                }
                continue;
            }
            // End of the stream (or a read error): this pipe is done.
            ok = ok && n == 0;
            ::close(fds[i].fd);
            (is_out ? out_pipe_ : err_pipe_) = -1;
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
    int status = 0;
    pid_t got = 0;
    do
    {
        got = ::waitpid(static_cast<pid_t>(id_), &status, 0);
    } while (got < 0 && os::LastError() == EINTR);
    if (got < 0)
    {
        return false;
    }
    Decode(status, exit);
    reaped_ = true;
    return true;
}

bool Process::TryWait(bool* ended, ProcessExit* exit)
{
    *ended = false;
    if (!IsRunning())
    {
        return false;
    }
    int status = 0;
    pid_t got = 0;
    do
    {
        got = ::waitpid(static_cast<pid_t>(id_), &status, WNOHANG);
    } while (got < 0 && os::LastError() == EINTR);
    if (got < 0)
    {
        return false;
    }
    if (got == 0)
    {
        return true;
    }
    Decode(status, exit);
    reaped_ = true;
    *ended = true;
    return true;
}

bool Process::Kill()
{
    if (!IsRunning())
    {
        return false;
    }
    // The whole process group: the child made it at the spawn, so its own children are in it too.
    const pid_t pid = static_cast<pid_t>(id_);
    return ::kill(-pid, SIGKILL) == 0 || ::kill(pid, SIGKILL) == 0;
}

void Process::Reset()
{
    int out = static_cast<int>(out_pipe_);
    int err = static_cast<int>(err_pipe_);
    CloseIfOpen(&out);
    CloseIfOpen(&err);
    out_pipe_ = -1;
    err_pipe_ = -1;
    id_ = 0;
    reaped_ = true;
}

}  // namespace vse::os
