// Installs the crash handler before the first test runs, so a test binary that faults or calls abort() leaves a report
// on standard error and a minidump instead of waiting for a click: on Windows the C runtime's "abort() has been called"
// dialog and Windows Error Reporting's would otherwise hold the run (and the test runner) until someone closes them. A
// binary opts in by compiling this file in, as it does tests/support/register_backends.cpp. The dumps go to the
// directory the build names (ENGINE_TEST_CRASH_ROOT of build_paths.h, under the build tree's test-tmp, and one
// directory per test binary), never the user's crash directory.
#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "build_paths.h"
#include "cstr/format.h"
#include "debug/crash_context.h"
#include "debug/crash_handler.h"
#include "debug/stack_trace.h"
#include "debug/thread_info.h"

namespace
{

class CrashHandlerListener : public Catch::EventListenerBase
{
public:
    using Catch::EventListenerBase::EventListenerBase;

    void testRunStarting(const Catch::TestRunInfo& info) override
    {
        // The test binary's own name (Catch2 names the run after the program as it was started): its dumps get a
        // directory of their own, so the binaries of one run do not mix theirs.
        const char* name = info.name.data();
        vse::usize length = info.name.size();
        vse::usize start = 0;
        for (vse::usize i = 0; i < length; ++i)
        {
            if (name[i] == '/' || name[i] == '\\')
            {
                start = i + 1;
            }
        }
        vse::FormatTo(directory_, sizeof directory_, "%s/%.*s", vse::build_paths::ENGINE_TEST_CRASH_ROOT,
                      static_cast<int>(length - start), name + start);
        vse::debug::InitDebugFacilities();
        vse::debug::InitCrashContext(0, nullptr);
        vse::debug::CrashHandlerOptions options;
        options.dump_directory = directory_;
        vse::debug::InstallCrashHandler(options);  // a failure is logged; the run goes on without a handler
        vse::debug::SetCrashThreadName("test-main");
    }

private:
    char directory_[1024];
};

}  // namespace

CATCH_REGISTER_LISTENER(CrashHandlerListener)
