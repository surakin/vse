// os::Process (engine/foundation/os/process.h), the child processes the build tool starts: exit codes, both output
// pipes at once, environment, working directory, files, killing, and the Windows quoting rules (checked everywhere).
#include "build_defs.h"
#include "os/os.h"
#include "os/process.h"

#include "io/file.h"
#include "io/file_system.h"
#include "io/path.h"
#include "containers/array.h"
#include "lang/initializer_list.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace
{

using vse::StringView;
using vse::os::Process;
using vse::os::ProcessExit;
using vse::os::ProcessOptions;
using vse::os::ProcessOutput;
using vse::os::SpawnError;
using Bytes = vse::Vector<vse::u8, vse::HeapAllocator>;

StringView ViewOf(const Bytes& bytes)
{
    return StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size());
}

// Runs the helper with the given arguments, standard output (and standard error) to pipes; returns how it ended.
ProcessExit RunChild(vse::InitializerList<StringView> args, Bytes* out, Bytes* err = nullptr,
                     vse::Span<const StringView> environment = {}, bool replace = false, StringView cwd = "")
{
    vse::Vector<StringView, vse::HeapAllocator> list;
    for (StringView a : args)
    {
        list.Push(a);
    }
    ProcessOptions options;
    options.program = vse::build_paths::PROCESS_CHILD_PATH;
    options.arguments = vse::Span<const StringView>(list.Data(), list.Size());
    options.environment = environment;
    options.replace_environment = replace;
    options.working_directory = cwd;
    options.stdout_to = ProcessOutput::Pipe;
    options.stderr_to = err != nullptr ? ProcessOutput::Pipe : ProcessOutput::Null;
    Process child;
    REQUIRE(Process::Spawn(options, &child) == SpawnError::None);
    CHECK(child.IsRunning());
    REQUIRE(child.CollectOutput(out, err));
    ProcessExit exit;
    REQUIRE(child.Wait(&exit));
    CHECK_FALSE(child.IsRunning());
    return exit;
}

}  // namespace

TEST_CASE("Process: a child's exit code reaches the parent", "[process]")
{
    Bytes out;
    CHECK(RunChild({"exit", "0"}, &out).Succeeded());
    const ProcessExit failed = RunChild({"exit", "3"}, &out);
    CHECK_FALSE(failed.Succeeded());
    CHECK_FALSE(failed.signaled);
    CHECK(failed.code == 3);
}

TEST_CASE("Process: both output pipes are drained together, so a child that fills both does not block", "[process]")
{
    Bytes out;
    Bytes err;
    // 1 MiB on each stream, far more than a pipe holds.
    const ProcessExit exit = RunChild({"both", "1048576"}, &out, &err);
    CHECK(exit.Succeeded());
    CHECK(out.Size() == 1048576);
    CHECK(err.Size() == 1048576);
}

TEST_CASE("Process: arguments arrive one by one, blanks, quotes and backslashes included", "[process]")
{
    Bytes out;
    CHECK(RunChild({"echo", "plain", "two words", "", "quo\"te", "back\\slash", "trail\\"}, &out).Succeeded());
    CHECK(ViewOf(out) == StringView("[plain]\n[two words]\n[]\n[quo\"te]\n[back\\slash]\n[trail\\]\n"));
}

TEST_CASE("Process: the environment is inherited, overridden or replaced", "[process]")
{
    const vse::Array<StringView, 1> set{{"VSE_PROCESS_TEST=hello world"}};
    Bytes out;
    CHECK(RunChild({"env", "VSE_PROCESS_TEST"}, &out, nullptr, vse::Span<const StringView>(set.Data(), set.Size()))
              .Succeeded());
    CHECK(ViewOf(out) == StringView("hello world"));
    out.Clear();
    CHECK(RunChild({"env", "VSE_PROCESS_TEST"}, &out).Succeeded());
    CHECK(ViewOf(out) == StringView("<unset>"));
#if !ENGINE_PLATFORM_WINDOWS  // a Windows process needs SystemRoot and friends to start at all
    out.Clear();
    CHECK(RunChild({"env", "PATH"}, &out, nullptr, vse::Span<const StringView>(set.Data(), set.Size()), true)
              .Succeeded());
    CHECK(ViewOf(out) == StringView("<unset>"));
#endif
}

TEST_CASE("Process: the working directory is the one asked for", "[process]")
{
    const vse::io::Path dir{StringView(vse::build_paths::PROCESS_TEST_TMP_DIR)};
    REQUIRE(vse::io::CreateDirectories(dir).Ok());
    const StringView marker("here");
    REQUIRE(vse::io::WriteFile(dir.Join("marker.txt"), marker.Data(), marker.Length()).Ok());
    Bytes out;
    CHECK(RunChild({"exists", "marker.txt"}, &out, nullptr, {}, false, dir.View()).Succeeded());
    CHECK(ViewOf(out) == StringView("yes"));
    out.Clear();
    CHECK(RunChild({"exists", "marker.txt"}, &out).Succeeded());
    CHECK(ViewOf(out) == StringView("no"));
}

TEST_CASE("Process: output to a file, standard error joined to standard output, standard input empty", "[process]")
{
    const vse::io::Path dir{StringView(vse::build_paths::PROCESS_TEST_TMP_DIR)};
    REQUIRE(vse::io::CreateDirectories(dir).Ok());
    const vse::io::Path file = dir.Join("out.txt");
    const vse::Array<StringView, 2> args{{"both", "8192"}};
    ProcessOptions options;
    options.program = vse::build_paths::PROCESS_CHILD_PATH;
    options.arguments = vse::Span<const StringView>(args.Data(), args.Size());
    options.stdout_to = ProcessOutput::File;
    options.stdout_file = file.View();
    options.stderr_to = ProcessOutput::Stdout;
    Process child;
    REQUIRE(Process::Spawn(options, &child) == SpawnError::None);
    ProcessExit exit;
    REQUIRE(child.Wait(&exit));
    CHECK(exit.Succeeded());
    Bytes written;
    REQUIRE(vse::io::ReadFile(file, &written).Ok());
    CHECK(written.Size() == 16384);

    Bytes out;
    CHECK(RunChild({"stdin"}, &out).Succeeded());
    CHECK(ViewOf(out) == StringView("0"));
}

TEST_CASE("Process: a running child can be checked, killed and reaped", "[process]")
{
    const vse::Array<StringView, 2> args{{"sleep", "60"}};
    ProcessOptions options;
    options.program = vse::build_paths::PROCESS_CHILD_PATH;
    options.arguments = vse::Span<const StringView>(args.Data(), args.Size());
    options.stdout_to = ProcessOutput::Null;
    options.stderr_to = ProcessOutput::Null;
    Process child;
    REQUIRE(Process::Spawn(options, &child) == SpawnError::None);
    CHECK(child.Id() != 0);
    bool ended = true;
    ProcessExit exit;
    REQUIRE(child.TryWait(&ended, &exit));
    CHECK_FALSE(ended);
    const vse::u64 start = vse::os::MonotonicTimeNanos();
    REQUIRE(child.Kill());
    REQUIRE(child.Wait(&exit));
    CHECK_FALSE(exit.Succeeded());
#if !ENGINE_PLATFORM_WINDOWS
    CHECK(exit.signaled);
#endif
    CHECK(vse::os::MonotonicTimeNanos() - start < vse::u64{10} * 1000000000);
    CHECK_FALSE(child.Kill());  // nothing left to kill
}

TEST_CASE("Process: destroying a running child's owner kills and reaps it", "[process]")
{
    const vse::u64 start = vse::os::MonotonicTimeNanos();
    {
        const vse::Array<StringView, 2> args{{"sleep", "60"}};
        ProcessOptions options;
        options.program = vse::build_paths::PROCESS_CHILD_PATH;
        options.arguments = vse::Span<const StringView>(args.Data(), args.Size());
        Process child;
        REQUIRE(Process::Spawn(options, &child) == SpawnError::None);
        Process moved(vse::Move(child));  // the moved-from owner has nothing left to kill
        CHECK_FALSE(child.IsRunning());
        CHECK(moved.IsRunning());
    }
    CHECK(vse::os::MonotonicTimeNanos() - start < vse::u64{10} * 1000000000);
}

TEST_CASE("Process: a program that does not exist, and options that make no sense", "[process]")
{
    ProcessOptions options;
    options.program = "/no/such/program/vse-process-test";
    Process child;
    int code = 0;
    CHECK(Process::Spawn(options, &child, &code) == SpawnError::NotFound);
    CHECK(code != 0);
    CHECK_FALSE(child.IsRunning());
    options.program = "";
    CHECK(Process::Spawn(options, &child) == SpawnError::BadOptions);
    options.program = vse::build_paths::PROCESS_CHILD_PATH;
    options.stdout_to = ProcessOutput::Stdout;
    CHECK(Process::Spawn(options, &child) == SpawnError::BadOptions);
    // A relative program path with a working directory: POSIX and Windows would look in different places.
    options.stdout_to = ProcessOutput::Null;
    options.program = "bin/tool";
    options.working_directory = "/tmp";
    CHECK(Process::Spawn(options, &child) == SpawnError::BadOptions);
    CHECK(vse::os::Detail_RelativeProgramWithDirectory(options));
    options.program = "tool";  // a bare name has no directory part: allowed
    CHECK_FALSE(vse::os::Detail_RelativeProgramWithDirectory(options));
    options.program = "C:\\bin\\tool.exe";
    CHECK_FALSE(vse::os::Detail_RelativeProgramWithDirectory(options));
    CHECK(StringView(vse::os::SpawnErrorName(SpawnError::NotFound)) == StringView("not_found"));
}

TEST_CASE("Process: the batch files Windows would hand to cmd.exe are recognized, checked on every platform",
          "[process]")
{
    using vse::os::Detail_IsWindowsBatchFile;
    CHECK(Detail_IsWindowsBatchFile("C:\\tools\\build.bat"));
    CHECK(Detail_IsWindowsBatchFile("run.CMD"));
    CHECK(Detail_IsWindowsBatchFile("run.Bat. . "));  // trailing dots and blanks are ignored by Windows
    CHECK_FALSE(Detail_IsWindowsBatchFile("cl.exe"));
    CHECK_FALSE(Detail_IsWindowsBatchFile("bat"));
    CHECK_FALSE(Detail_IsWindowsBatchFile("notabat"));
    CHECK_FALSE(Detail_IsWindowsBatchFile("dir.bat\\tool.exe"));
    // `.` and `..` segments are folded as Windows folds them before running the name.
    CHECK(Detail_IsWindowsBatchFile("run.bat\\."));
    CHECK(Detail_IsWindowsBatchFile("run.bat/."));
    CHECK(Detail_IsWindowsBatchFile("run.bat\\x\\.."));
    CHECK(Detail_IsWindowsBatchFile("C:\\a\\run.cmd .\\..\\run.cmd"));
    CHECK_FALSE(Detail_IsWindowsBatchFile("tools\\run.bat\\..\\cl.exe"));
}

TEST_CASE("Process: a NUL inside any text of the options is refused", "[process]")
{
    const StringView with_nul("run.exe\0.bat", 12);
    ProcessOptions options;
    options.program = with_nul;
    CHECK(vse::os::Detail_HasEmbeddedNul(options));
    Process child;
    CHECK(Process::Spawn(options, &child) == SpawnError::BadOptions);
    options.program = vse::build_paths::PROCESS_CHILD_PATH;
    CHECK_FALSE(vse::os::Detail_HasEmbeddedNul(options));
    const vse::Array<StringView, 2> args{{"exit", StringView("0\0x", 3)}};
    options.arguments = vse::Span<const StringView>(args.Data(), args.Size());
    CHECK(Process::Spawn(options, &child) == SpawnError::BadOptions);
    options.arguments = {};
    const vse::Array<StringView, 1> env{{StringView("A=1\0B=2", 7)}};
    options.environment = vse::Span<const StringView>(env.Data(), env.Size());
    CHECK(Process::Spawn(options, &child) == SpawnError::BadOptions);
    CHECK_FALSE(child.IsRunning());
}

TEST_CASE("Process: Windows command-line quoting, checked on every platform", "[process]")
{
    struct Case
    {
        const char* argument;
        const char* quoted;
    };
    const vse::Array<Case, 10> cases{{
        {"plain", "plain"},
        {"", "\"\""},
        {"two words", "\"two words\""},
        {"tab\there", "\"tab\there\""},
        {"quo\"te", "\"quo\\\"te\""},
        {"back\\slash", "back\\slash"},
        {"back\\\\slashes", "back\\\\slashes"},
        {"a b\\", "\"a b\\\\\""},
        {"a\\\"b c", "\"a\\\\\\\"b c\""},
        {"C:\\Program Files\\x\\", "\"C:\\Program Files\\x\\\\\""},
    }};
    for (const Case& c : cases)
    {
        vse::String<vse::HeapAllocator> line(vse::HeapAllocator::Default());
        vse::os::AppendWindowsArgument(StringView(c.argument), &line);
        INFO("argument: " << c.argument);
        CHECK(line.View() == StringView(c.quoted));
    }
    vse::String<vse::HeapAllocator> line(vse::HeapAllocator::Default());
    vse::os::AppendWindowsArgument("cl.exe", &line);
    vse::os::AppendWindowsArgument("/Fo out dir\\", &line);
    CHECK(line.View() == StringView("cl.exe \"/Fo out dir\\\\\""));
}
