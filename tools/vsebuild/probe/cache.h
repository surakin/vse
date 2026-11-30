#pragma once
// The configure cache of a build tree (`.vsebuild/configure-cache`): the toolchain, the flavors and the probe results
// of the last configure, with every question that configure asked the machine and the answer it got (environment
// variables, files and directories that were or were not there, the content of the files it read, the size and time of
// each program it ran, the registry values). A later configure with the same choices asks the questions again; when
// every answer is the same the results are used as they are, so a new compiler, a changed `.pc` file or another
// `PKG_CONFIG_PATH` reconfigures. `vsebuild configure --fresh` ignores the cache. The format is the tool's own.
#include "configurations.h"
#include "probe/probes.h"

namespace vsebuild
{

/// A host that answers through another and keeps every question with its answer.
class RecordingHost final : public DiscoveryHost
{
public:
    explicit RecordingHost(DiscoveryHost* inner) : inner_(inner) {}

    Platform HostPlatform() const override { return inner_->HostPlatform(); }
    bool HostRunsArm64() override;
    bool GetEnvironment(vse::StringView name, Text* out) const override;
    bool FileExists(vse::StringView path) const override;
    bool DirectoryExists(vse::StringView path) const override;
    bool ListDirectory(vse::StringView path, List<Text>* names) const override;
    bool ReadTextFile(vse::StringView path, Text* out) const override;
    bool WriteTextFile(vse::StringView path, vse::StringView text) override;
    bool Run(vse::StringView program, vse::Span<const vse::StringView> arguments, vse::u32 timeout_ms,
             RunResult* out) override;
    bool FileStamp(vse::StringView path, Text* out) const override;
    bool ReadRegistry(vse::StringView key, vse::StringView value, Text* out) const override;
    bool HasEnvironment(vse::StringView name) const override;
    bool RemoveTree(vse::StringView path) override;

    /// The questions and answers so far, one line each in the cache's format.
    const List<Text>& Questions() const { return questions_; }

private:
    void Record(vse::StringView kind, vse::StringView a, bool answer, vse::StringView b = vse::StringView(),
                vse::StringView c = vse::StringView()) const;

    DiscoveryHost* inner_;
    mutable List<Text> questions_;
};

/// Writes the cache text of a configure: its choices, its questions and its results.
void WriteConfigureCache(const Choices& choices, const RecordingHost& host, const ConfiguredTree& tree,
                         const ProbeResults& probes, Text* out);

/// Reads a cache text. It is used only when it was written by this tool version for the same choices and every
/// question gets the same answer from `host` now.
///
/// - Param why: receives why it is not used (empty when there was nothing to read).
/// - Returns: true with the results filled (their `choices` copied from `choices`) when it is used.
bool ReadConfigureCache(vse::StringView text, const Choices& choices, DiscoveryHost* host, ConfiguredTree* tree,
                        ProbeResults* probes, Text* why);

}  // namespace vsebuild
