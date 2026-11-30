#pragma once
// What the compiler discovery asks of the machine: environment variables, files, directories, the Windows registry and
// the programs it runs (`clang++ --version`, `vswhere`, `xcrun`). The discovery only talks to a DiscoveryHost, so the
// Windows and macOS rules run on any machine against a recorded one (tests/vsebuild/fixtures/toolchain).
//
// Paths are texts with `/` between components (a Windows path is written `C:/Program Files/...`), as the discovery
// joins them; SystemHost hands them to the file layer in the machine's own style.
#include "common.h"
#include "scan/target.h"

#include "containers/span.h"

namespace vsebuild
{

/// What a program the discovery ran printed and how it ended.
struct RunResult
{
    bool started = false;        ///< Whether the program could be started at all.
    int exit_code = -1;          ///< Its exit code (-1 when it did not start or was ended by a signal).
    Text output = MakeText("");  ///< Its standard output and standard error, in the order written.
    bool timed_out = false;      ///< Whether it was killed for running past its timeout.
};

/// The machine as the discovery sees it.
class DiscoveryHost
{
public:
    virtual ~DiscoveryHost() = default;

    /// The platform the tool runs on (the host, not the configuration's target).
    virtual Platform HostPlatform() const = 0;
    /// Whether the host can run arm64 programs (an Apple silicon Mac, even when the tool itself runs under Rosetta 2).
    virtual bool HostRunsArm64() = 0;
    /// Returns false when the variable is unset or empty.
    virtual bool GetEnvironment(vse::StringView name, Text* out) const = 0;
    /// Whether a file (not a directory) is there.
    virtual bool FileExists(vse::StringView path) const = 0;
    /// Whether a directory is there.
    virtual bool DirectoryExists(vse::StringView path) const = 0;
    /// The names of a directory's entries, sorted bytewise; false when it cannot be listed.
    virtual bool ListDirectory(vse::StringView path, List<Text>* names) const = 0;
    /// Reads a whole text file; false when it cannot be read.
    virtual bool ReadTextFile(vse::StringView path, Text* out) const = 0;
    /// Writes a whole text file, making its directory first; false on failure.
    virtual bool WriteTextFile(vse::StringView path, vse::StringView text) = 0;
    /// Runs a program (never through a shell) and waits for it; false when it could not be started.
    ///
    /// - Param timeout_ms: 0 to wait as long as it runs; otherwise a program still running after it is killed, and the
    ///   result is `started` with `exit_code` -1 and `timed_out`.
    virtual bool Run(vse::StringView program, vse::Span<const vse::StringView> arguments, vse::u32 timeout_ms,
                     RunResult* out) = 0;
    /// Whether an environment variable is set, also to an empty value (`GetEnvironment` answers false for both).
    virtual bool HasEnvironment(vse::StringView name) const = 0;
    /// Removes a directory and everything in it; true when it is gone (also when it was never there).
    virtual bool RemoveTree(vse::StringView path) = 0;
    /// What changes when a file changes, without reading it (its size and modification time); false when it is not
    /// there. The configure cache compares it for the programs it ran.
    virtual bool FileStamp(vse::StringView path, Text* out) const = 0;
    /// Reads a string value of the Windows registry (`HKLM\SOFTWARE\...`); an empty `value` reads the key's default
    /// value. False when it is not there, and always on another platform.
    virtual bool ReadRegistry(vse::StringView key, vse::StringView value, Text* out) const = 0;
};

/// The machine the tool runs on.
class SystemHost final : public DiscoveryHost
{
public:
    Platform HostPlatform() const override;
    bool HostRunsArm64() override;
    bool GetEnvironment(vse::StringView name, Text* out) const override;
    bool FileExists(vse::StringView path) const override;
    bool DirectoryExists(vse::StringView path) const override;
    bool ListDirectory(vse::StringView path, List<Text>* names) const override;
    bool ReadTextFile(vse::StringView path, Text* out) const override;
    bool WriteTextFile(vse::StringView path, vse::StringView text) override;
    bool Run(vse::StringView program, vse::Span<const vse::StringView> arguments, vse::u32 timeout_ms,
             RunResult* out) override;
    /// Where a run with a timeout puts the program's output (it is read from a file, so the wait can end); without
    /// one, a timeout is not applied.
    void SetScratchDirectory(vse::StringView directory) { scratch_ = MakeText(directory); }
    bool FileStamp(vse::StringView path, Text* out) const override;
    bool ReadRegistry(vse::StringView key, vse::StringView value, Text* out) const override;
    bool HasEnvironment(vse::StringView name) const override;
    bool RemoveTree(vse::StringView path) override;

private:
    Text scratch_ = MakeText("");
};

/// Looks a program up in the host's `PATH`: the first entry holding `name` (on a Windows host, `name.exe` when the name
/// has no extension). Only absolute entries are searched, on every platform: an empty or relative one would make the
/// result depend on the directory the tool runs in. False when it is not found.
bool FindInPath(const DiscoveryHost& host, vse::StringView name, Text* out);

/// Returns a path with `\` turned into `/` and trailing `/` dropped (a root such as `C:/` or `/` keeps its own).
Text NormalizePath(vse::StringView path);

/// Returns `a/b`, or `b` alone when `a` is empty.
Text JoinPath(vse::StringView a, vse::StringView b);

/// As [[JoinPath]], for a joined path joined again (`JoinPath(JoinPath(a, b), c)`).
inline Text JoinPath(const Text& a, vse::StringView b)
{
    return JoinPath(a.View(), b);
}

/// Reads a registry string on Windows (windows/registry_windows.cpp); returns false on every other platform.
bool ReadWindowsRegistryString(vse::StringView key, vse::StringView value, Text* out);

}  // namespace vsebuild
