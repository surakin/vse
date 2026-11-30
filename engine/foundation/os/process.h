#pragma once
#include "containers/span.h"
#include "containers/vector.h"
#include "mem/heap_allocator.h"
#include "string/string.h"
#include "string_view.h"
#include "types.h"

//! Child processes: start a program, collect its output, wait for it or kill it.
//!
//! A program is started with its arguments (never through a shell), its environment, its working directory and where
//! its output goes. The child's standard input is always empty (`/dev/null`, `NUL`). Each of its standard output and
//! error goes to the parent's console, to a pipe the parent reads, to nothing, or to a file; standard error may also
//! join standard output. A child runs in its own process group (a job object on Windows), so [[os::Process::Kill]] also
//! ends the processes it started (a compiler driver's own children). Among children started through `os::Process`, a
//! pipe is never inherited by a child it was not made for, even when several threads start children at once; a child
//! started another way at the same moment (on macOS and Windows) may still inherit one.
//!
//! The death-test helper and the crash tests start their children their own way (they run under crash rules); this is
//! for tools: the build tool's compilers, linkers and tests.

namespace vse::os
{

/// Where a child's standard output or error goes.
enum class ProcessOutput : u8
{
    Inherit,  ///< The parent's own (the console, or wherever the parent's goes).
    Pipe,     ///< A pipe the parent reads with [[os::Process::CollectOutput]].
    Null,     ///< Discarded.
    File,     ///< A file, created or truncated (the path is in the options).
    Stdout,   ///< For standard error only: the same as standard output (one stream, in the order written).
};

/// How to start a child.
///
/// - Ownership: every view is borrowed for the call to [[os::Process::Spawn]] only.
struct ProcessOptions
{
    /// The program: a path, or a bare name looked up in `PATH` when `search_path` is set. With a `working_directory`, a
    /// path with a directory part must be absolute (POSIX and Windows would look for a relative one in different
    /// places).
    StringView program;
    /// Whether a bare program name is looked up in `PATH`. On Windows only the absolute entries of the child's `PATH`
    /// are searched (never the current directory or the system directories `CreateProcessW` would try first), the name
    /// as given and, without an extension, with `.exe`.
    bool search_path = false;
    /// The arguments after the program name (the child's `argv[1]` on). Each is passed as it is: no shell, no globbing.
    Span<const StringView> arguments;
    /// `NAME=value` entries: added to (or replacing the same names in) the parent's environment, or the whole
    /// environment when `replace_environment` is set.
    Span<const StringView> environment;
    /// Whether the child gets only `environment`, not the parent's.
    bool replace_environment = false;
    /// The child's working directory; empty for the parent's.
    StringView working_directory;
    /// Where standard output goes.
    ProcessOutput stdout_to = ProcessOutput::Inherit;
    /// Where standard error goes (`Stdout` joins it to standard output).
    ProcessOutput stderr_to = ProcessOutput::Inherit;
    /// The file of `stdout_to == File`.
    StringView stdout_file;
    /// The file of `stderr_to == File`.
    StringView stderr_file;
};

/// Why a child could not be started.
enum class SpawnError : u8
{
    None,              ///< Started.
    NotFound,          ///< The program (or the working directory, or an output file's directory) does not exist.
    PermissionDenied,  ///< The program cannot be run, or a directory or file cannot be used.
    TooMany,           ///< The system or the user is out of processes or descriptors.
    OutOfMemory,       ///< The system could not make the process.
    /// The options make no sense (an empty program, `Stdout` for standard output, a missing file), or on Windows the
    /// program is a batch file (`.bat`, `.cmd`: `cmd.exe` would read the arguments by its own rules, so they could run
    /// commands).
    BadOptions,
    Failed,  ///< Any other failure; the `system_code` of [[os::Process::Spawn]] holds the system's code.
};

/// Returns a short name for a spawn error (`not_found`, `permission_denied`, ...).
///
/// - Returns: a static string.
/// - Fails: never.
const char* SpawnErrorName(SpawnError error);

/// How a child ended.
struct ProcessExit
{
    bool signaled = false;  ///< Ended by a signal (POSIX) rather than by exiting.
    int code = 0;           ///< The exit code (Windows: the full 32-bit status, an exception code for a crash).
    int signal = 0;         ///< The signal that ended it, when `signaled`.

    /// Returns whether the child exited normally with code 0.
    bool Succeeded() const { return !signaled && code == 0; }
};

/// A started child process.
///
/// - Thread-safety: thread-compatible: one thread uses a `Process` at a time; different processes may be used from
///   different threads at once.
/// - Ownership: owns the child and the parent's ends of its pipes. Destroying a `Process` whose child still runs kills
///   it (and its process group) and waits for it, so no child outlives its owner unseen and none is left a zombie.
class Process
{
public:
    /// An empty process (nothing started).
    Process() = default;
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    /// Moves the child to a new owner; the old one is left empty.
    Process(Process&& other) noexcept;
    /// Kills this object's child (see the destructor) and takes the other's.
    Process& operator=(Process&& other) noexcept;
    /// Kills a child that still runs and waits for it.
    ~Process();

    /// Starts a child.
    ///
    /// - Param options: what to run and how; borrowed for the call.
    /// - Param out: receives the started child; unchanged on failure.
    /// - Param system_code: receives the system's error code on failure (`errno`, `GetLastError()`); may be null.
    /// - Returns: `SpawnError::None` when the child started.
    /// - Fails: returns why it could not start; nothing is left behind.
    static SpawnError Spawn(const ProcessOptions& options, Process* out, int* system_code = nullptr);

    /// Returns whether this object holds a child (started and not yet reaped by [[os::Process::Wait]]).
    bool IsRunning() const;

    /// Reads the child's piped output until it closes both streams.
    ///
    /// Standard output and standard error (those that go to a pipe) are read together, so neither pipe fills up while
    /// the other is read. Appends to `out` and `err`; either may be null when that stream is not a pipe or not wanted
    /// (its bytes are then read and dropped).
    ///
    /// - Returns: false when reading failed (the bytes read so far are kept).
    /// - Fails: returns false on a read error.
    bool CollectOutput(Vector<u8, HeapAllocator>* out, Vector<u8, HeapAllocator>* err);

    /// Waits for the child to end and reaps it.
    ///
    /// - Param exit: receives how it ended.
    /// - Returns: false when there is no child or waiting failed.
    /// - Fails: returns false.
    bool Wait(ProcessExit* exit);

    /// Checks whether the child has ended, without waiting; reaps it if so.
    ///
    /// - Param ended: receives whether it has ended.
    /// - Param exit: receives how it ended, when it has.
    /// - Returns: false when there is no child or the check failed.
    /// - Fails: returns false.
    bool TryWait(bool* ended, ProcessExit* exit);

    /// Kills the child and the processes it started. It still has to be reaped with [[os::Process::Wait]].
    ///
    /// - Returns: false when there is no child or the system refused.
    /// - Fails: returns false.
    bool Kill();

    /// Returns the child's process id (0 when there is none).
    u64 Id() const { return id_; }

private:
    void Release();  // kills and reaps a running child, then closes everything
    void Reset();    // closes the pipes and handles (per platform)

    u64 id_ = 0;              // pid, or the Windows process id
    void* handle_ = nullptr;  // Windows: the process handle
    void* job_ = nullptr;     // Windows: the job object the child (and its children) belong to
    i64 out_pipe_ = -1;       // the parent's read end of standard output's pipe (a descriptor or a HANDLE)
    i64 err_pipe_ = -1;       // the same for standard error
    bool reaped_ = true;
};

/// Returns whether the options name a relative program path with a directory part together with a working directory,
/// which [[os::Process::Spawn]] refuses.
///
/// - Returns: true when `program` has a `/` or `\` but is not absolute, and `working_directory` is not empty.
/// - Fails: never.
/// - Internal: shared by the platform backends; declared here so both use one rule.
bool Detail_RelativeProgramWithDirectory(const ProcessOptions& options);

/// Returns whether Windows would run a program path through `cmd.exe` (a batch file), which [[os::Process::Spawn]]
/// refuses on Windows: `cmd.exe` reads its command line by its own rules, so arguments quoted for `argv` could run
/// commands.
///
/// - Returns: true when the name Windows would run ends in `.bat` or `.cmd`, any case: the path's `.` and `..` segments
///   folded, then the trailing dots and blanks of the name dropped, as Windows does.
/// - Fails: never.
/// - Internal: the Windows backend's rule, declared here so it is tested on every platform.
bool Detail_IsWindowsBatchFile(StringView path);

/// Returns whether any text of the options holds a NUL byte, which [[os::Process::Spawn]] refuses: the system would
/// read each text only up to it, so a check and the system could see different names.
///
/// - Returns: true when the program, an argument, an environment entry, the working directory or an output file holds a
///   NUL.
/// - Fails: never.
/// - Internal: shared by the platform backends.
bool Detail_HasEmbeddedNul(const ProcessOptions& options);

/// Appends one argument to a Windows command line, quoted as the C runtime's `argv` parser expects.
///
/// The rules `CommandLineToArgvW` undoes: no quotes when the argument is not empty and has no blank, tab or quote;
/// otherwise in quotes, with each quote preceded by a backslash and the backslashes before a quote (or before the
/// closing quote) doubled. A space separates it from what is already there.
///
/// - Param argument: the argument as the child should see it.
/// - Param command_line: the command line so far; the argument is appended.
/// - Fails: never.
void AppendWindowsArgument(StringView argument, String<HeapAllocator>* command_line);

}  // namespace vse::os
