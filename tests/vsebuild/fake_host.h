#pragma once
// A recorded machine for the compiler discovery's tests (toolchain/host.h): the Windows and macOS rules run on Linux
// against a text that says what the machine has. One line per fact, `#` comments:
//
//   host windows|linux|macos          the host platform (linux by default)
//   arm64                             the host runs arm64 programs
//   env NAME=value                    an environment variable
//   file PATH                         an empty file (its directories exist too)
//   file PATH = TEXT                  a file holding TEXT (`\n` is a line break)
//   nofile PATH                       removes a file an earlier line made (a test's own lines change a fixture)
//   dir PATH                          a directory
//   registry KEY | VALUE = DATA       a registry string (an empty VALUE is the key's default value)
//   run PROGRAM [| ARG]... => EXIT [| OUTPUT]
//                                     a program the discovery may run: it answers a call when the program is the same
//                                     and every ARG given is among the call's arguments (the last such line wins, so
//                                     a test's own lines override the fixture's);
//                                     OUTPUT is what it prints (`\n` is a line break)
#include "toolchain/host.h"

namespace vsebuild::test
{

/// A machine read from a fixture text.
class FakeHost final : public DiscoveryHost
{
public:
    /// Reads a fixture; false (and `error`) on a line it does not understand.
    bool Load(vse::StringView text, Text* error);

    Platform HostPlatform() const override { return platform_; }
    bool HostRunsArm64() override { return arm64_; }
    bool GetEnvironment(vse::StringView name, Text* out) const override;
    bool FileExists(vse::StringView path) const override;
    bool DirectoryExists(vse::StringView path) const override;
    bool ListDirectory(vse::StringView path, List<Text>* names) const override;
    bool ReadTextFile(vse::StringView path, Text* out) const override;
    bool WriteTextFile(vse::StringView path, vse::StringView text) override;
    bool Run(vse::StringView program, vse::Span<const vse::StringView> arguments, vse::u32 timeout_ms,
             RunResult* out) override;
    bool ReadRegistry(vse::StringView key, vse::StringView value, Text* out) const override;
    bool HasEnvironment(vse::StringView name) const override { return Find(environment_, name) != nullptr; }
    bool RemoveTree(vse::StringView path) override;
    /// A file's stamp is its content.
    bool FileStamp(vse::StringView path, Text* out) const override { return ReadTextFile(path, out); }

    /// Every call of Run so far: the program and its arguments, separated by single blanks.
    const List<Text>& Calls() const { return calls_; }
    /// The timeout of the last call of Run.
    vse::u32 LastTimeoutMs() const { return last_timeout_ms_; }
    /// How many files were written so far.
    vse::usize Writes() const { return writes_; }

private:
    struct Entry
    {
        Text key = MakeText("");
        Text value = MakeText("");
    };
    struct Rule
    {
        Text program = MakeText("");
        List<Text> arguments;
        int exit_code = 0;
        Text output = MakeText("");
    };
    void AddDirectories(vse::StringView path);
    const Entry* Find(const List<Entry>& list, vse::StringView key) const;

    Platform platform_ = Platform::Linux;
    bool arm64_ = false;
    List<Entry> environment_;
    List<Entry> files_;
    List<Text> directories_;
    List<Entry> registry_;
    List<Rule> rules_;
    List<Text> calls_;
    vse::u32 last_timeout_ms_ = 0;
    vse::usize writes_ = 0;
};

/// Reads a fixture file of tests/vsebuild/fixtures/toolchain into a host; fails the test when it cannot.
void LoadFixture(const char* name, FakeHost* host, vse::StringView extra_lines = vse::StringView());

}  // namespace vsebuild::test
