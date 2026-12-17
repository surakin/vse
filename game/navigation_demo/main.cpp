// navigation_demo: the navigation module's demonstration level run headless. It steps the scene for `--frames` fixed
// steps on `--threads` scheduler participants and prints the state hash, which is the same at any thread count.
//
//   navigation_demo [--frames N] [--threads N] [--agents N] [--hash]
//
// `--hash` prints only the final hash (for a test to compare); otherwise a line every 100 frames and a summary.
#include "containers/span.h"
#include "cstr/cstr.h"
#include "cstr/number.h"
#include "debug/program_setup.h"
#include "nav_demo_world.h"
#include "log/output.h"
#include "mem/heap_allocator.h"
#include "os/command_line.h"
#include "os/os.h"

using namespace vse;

namespace
{

// A whole non-negative decimal number.
bool Number(const char* text, i64* out)
{
    if (*text == '\0')
    {
        return false;
    }
    i64 value = 0;
    for (const char* c = text; *c != '\0'; ++c)
    {
        if (*c < '0' || *c > '9' || value > 100000000)
        {
            return false;
        }
        value = value * 10 + (*c - '0');
    }
    *out = value;
    return true;
}

}  // namespace

int main(int argc, char** argv)
{
    static const os::CommandLineOption kOptions[] = {{"frames", true},           {"threads", true},
                                                     {"agents", true},           {"hash", false},
                                                     debug::kCrashHandlerOption, debug::kCrashTestOption};
    const os::CommandLine<HeapAllocator> line(
        HeapAllocator::Default(), argc, argv,
        Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0])));
    if (!line.Ok() || line.ArgCount() != 0)
    {
        out::PrintError("usage: %s [--frames N] [--threads N] [--agents N] [--hash]\n", line.ProgramName().Data());
        return 2;
    }
    i64 frames = 0;
    i64 threads = 0;
    i64 agents = 0;
    if (!Number(line.OptionOr("frames", "900"), &frames) || !Number(line.OptionOr("threads", "2"), &threads) ||
        !Number(line.OptionOr("agents", "200"), &agents) || frames > 1000000 || threads < 1 || threads > 16 ||
        agents > 1000)
    {
        out::PrintError("navigation_demo: --frames is a number, --threads 1 to 16 and --agents 0 to 1000\n");
        return 2;
    }
    nav_demo::DemoWorld world(static_cast<usize>(threads), static_cast<u32>(agents));
    const bool only_hash = line.HasFlag("hash");
    if (!only_hash)
    {
        out::Print("baked %u tiles in %.3f s; %u agents\n", static_cast<unsigned>(world.TileCount()),
                   world.BakeSeconds(), static_cast<unsigned>(world.AgentCount()));
    }
    for (i64 f = 0; f < frames; ++f)
    {
        world.Step();
        if (!only_hash && (f + 1) % 100 == 0)
        {
            out::Print("frame %u: hash %016llx\n", static_cast<unsigned>(f + 1),
                       static_cast<unsigned long long>(world.Hash()));
        }
    }
    if (only_hash)
    {
        out::Print("%016llx\n", static_cast<unsigned long long>(world.Hash()));
        return 0;
    }
    out::Print("done: %u frames, %u agents: %u arrived, %u moving, %u waiting, %u blocked, %u failed; hash %016llx\n",
               static_cast<unsigned>(frames), static_cast<unsigned>(world.AgentCount()),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Arrived)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Moving)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Waiting)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Blocked)),
               static_cast<unsigned>(world.CountState(nav::CrowdState::Failed)),
               static_cast<unsigned long long>(world.Hash()));
    return 0;
}
