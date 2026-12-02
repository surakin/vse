#include "test/process_run.h"
#include "exec/files.h"
#include "os/os.h"
#include "sync/thread.h"

namespace vsebuild
{

ProgramResult RunProgram(const ProgramRun& run)
{
    ProgramResult result;
    List<vse::StringView> arguments;
    for (const Text& a : run.arguments)
    {
        arguments.Push(a.View());
    }
    List<vse::StringView> environment;
    for (const Text& e : run.environment)
    {
        environment.Push(e.View());
    }
    vse::os::ProcessOptions options;
    options.program = run.program.View();
    options.search_path = run.search_path;
    options.arguments = vse::Span<const vse::StringView>(arguments.Data(), arguments.Size());
    options.environment = vse::Span<const vse::StringView>(environment.Data(), environment.Size());
    options.working_directory = run.working_directory.View();
    options.stdout_to = vse::os::ProcessOutput::File;
    options.stdout_file = run.output_file.View();
    if (run.stderr_file.Length() > 0)
    {
        options.stderr_to = vse::os::ProcessOutput::File;
        options.stderr_file = run.stderr_file.View();
    }
    else
    {
        options.stderr_to = vse::os::ProcessOutput::Stdout;
    }
    const vse::u64 begin = vse::os::MonotonicTimeNanos();
    vse::os::Process process;
    const vse::os::SpawnError spawn = vse::os::Process::Spawn(options, &process);
    if (spawn != vse::os::SpawnError::None)
    {
        result.why = Concat({"cannot start ", run.program.View(), ": ", vse::os::SpawnErrorName(spawn)});
        return result;
    }
    result.started = true;
    vse::u64 nap_us = 200;
    bool ended = false;
    for (;;)
    {
        if (!process.TryWait(&ended, &result.exit))
        {
            process.Kill();
            process.Wait(&result.exit);
            result.why = MakeText("waiting for the program failed");
            result.failed = true;
            break;
        }
        if (ended)
        {
            break;
        }
        const vse::u64 elapsed = vse::os::MonotonicTimeNanos() - begin;
        if (run.timeout_seconds > 0 && elapsed > static_cast<vse::u64>(run.timeout_seconds) * 1000000000ULL)
        {
            process.Kill();
            process.Wait(&result.exit);
            result.timed_out = true;
            break;
        }
        if (run.stop != nullptr && run.stop->Load() > 0)
        {
            process.Kill();
            process.Wait(&result.exit);
            result.stopped = true;
            break;
        }
        vse::ThisThread::SleepForMicroseconds(nap_us);
        nap_us = nap_us < 10000 ? nap_us * 2 : nap_us;
    }
    result.nanoseconds = vse::os::MonotonicTimeNanos() - begin;
    return result;
}

}  // namespace vsebuild
