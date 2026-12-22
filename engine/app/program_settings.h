#pragma once

//! The settings front end of a program: its registry and `Settings` from the command line, the options every program
//! has (`--set`, `--settings`, `--save-settings`, `--list-settings`, `--help`) and the arguments left for the program.

#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "rhi/rhi.h"
#include "settings/settings.h"
#include "string/string.h"

namespace vse::app
{

/// The name of the backend a device description asks for, for messages.
///
/// - Param backend: the backend; `Auto` is what it resolves to here.
/// - Returns: `vulkan`, `dx12`, `metal` or `null`, or `graphics` when `auto` resolves to nothing.
/// - Fails: never.
/// - Ownership: the text is static.
const char* BackendLabel(rhi::Backend backend);

/// A program's settings.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owns the registry, the settings and the strings it hands out.
class ProgramSettings
{
public:
    /// Makes an empty front end.
    ///
    /// - Fails: never.
    ProgramSettings();
    /// Destroys the settings.
    ///
    /// - Fails: never.
    ~ProgramSettings();
    ProgramSettings(const ProgramSettings&) = delete;
    ProgramSettings& operator=(const ProgramSettings&) = delete;

    /// Registers the renderer, engine and log settings, loads every layer (the user's file, the environment, the
    /// command line) and prints what went wrong while loading. Call once.
    ///
    /// - Param app_name: names the user's settings file.
    /// - Param usage: the program's own `--help` text; copied.
    /// - Param argc: the argument count.
    /// - Param argv: the arguments.
    /// - Param register_more: registers the program's own settings first, so that their keys and flags load too; may
    ///   be null.
    /// - Param user: passed to `register_more`.
    /// - Returns: false (after printing why) for an error of the command line, such as an unknown `--set` key.
    /// - Fails: returns false, as described.
    /// - Ownership: copies `usage` and the arguments; `app_name` is borrowed for the call.
    bool Begin(const char* app_name, const char* usage, int argc, char** argv,
               void (*register_more)(settings::Registry*, void*) = nullptr, void* user = nullptr);

    /// The settings, after `Begin`.
    ///
    /// - Ownership: owned by this object.
    /// - Fails: never.
    settings::Settings& Get() { return *settings_; }
    /// The registry the settings were loaded with.
    ///
    /// - Ownership: owned by this object.
    /// - Fails: never.
    const settings::Registry& GetRegistry() const { return registry_; }

    /// The number of arguments the settings system did not take, the program's name included.
    ///
    /// - Fails: never.
    int RestCount() const { return rest_pointers_.Empty() ? 0 : static_cast<int>(rest_pointers_.Size()) - 1; }
    /// The arguments the settings system did not take, null-terminated, for the program's own parser.
    ///
    /// - Ownership: owned by this object.
    /// - Fails: never.
    char** RestArgs() { return rest_pointers_.Data(); }

    /// What a program's older flags mean as settings.
    ///
    /// - Thread-safety: thread-compatible plain data.
    struct Effective
    {
        char gpu[128] = {};                ///< The GPU asked for; empty for the best one.
        bool immediate = false;            ///< Whether presenting does not wait for the display.
        bool validation = false;           ///< Whether the validation layer was asked for.
        char window_backend[16] = "auto";  ///< `auto`, `wayland`, `x11`, `win32` or `cocoa`.
    };
    /// Reads them.
    ///
    /// - Returns: the values.
    /// - Fails: never.
    Effective ReadEffective();

    /// Gives a setting the value of an old flag of the program, as if given on the command line: it outranks files and
    /// the environment, is not written to the user's file, and yields to an explicit `--set`.
    ///
    /// - Param key: the setting.
    /// - Param text: its value.
    /// - Param flag: the flag, shown as the value's source.
    /// - Fails: as `Settings::SetFromCommandLine`.
    void SetLegacy(const char* key, const char* text, const char* flag);

    /// Fills the parts of a device description that are settings: the backend, the validation layer, the GPU, the
    /// pipeline cache and the frames in flight.
    ///
    /// - Param info: the description.
    /// - Ownership: the strings it then points to belong to this object.
    /// - Fails: never.
    void FillDeviceCreateInfo(rhi::DeviceCreateInfo* info);

    /// Handles `--help`, `--list-settings` and `--save-settings`, once the program has put its own flags into the
    /// settings.
    ///
    /// - Returns: the exit code if one of them was given, else -1 to carry on.
    /// - Fails: returns 1 when the settings could not be saved.
    int Finish();

private:
    char adapter_[128] = {};
    char cache_dir_[256] = {};
    settings::Registry registry_;
    UniquePtr<settings::Settings> settings_;
    String<HeapAllocator> usage_ = String<HeapAllocator>(HeapAllocator::Default());
    String<HeapAllocator> program_ = String<HeapAllocator>(HeapAllocator::Default());
    Vector<String<HeapAllocator>> rest_storage_;
    Vector<char*> rest_pointers_;
};

}  // namespace vse::app
