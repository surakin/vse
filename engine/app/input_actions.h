#pragma once

//! Named actions bound to keys and mouse buttons. The bindings are settings, so a user rebinds and saves them; a
//! program asks about actions, never about keys.

#include "app/input.h"
#include "containers/span.h"
#include "containers/vector.h"
#include "platform/input_binding.h"
#include "settings/settings.h"
#include "string_view.h"
#include "types.h"

namespace vse::app
{

/// The actions of a program. Each is a `Text` setting whose value lists bindings by name, separated by commas
/// (`"space,mouse_left"`; empty: unbound).
///
/// - Thread-safety: thread-compatible; the frame thread's.
/// - Ownership: owns the bindings; borrows the keys and defaults given to `Add`.
class InputActions
{
public:
    static constexpr u32 kNone = ~0u;       ///< No action.
    static constexpr u32 kMaxActions = 64;  ///< The most actions.

    /// Declares an action.
    ///
    /// - Param key: its setting's key, `input.<name>`.
    /// - Param bindings: the default bindings.
    /// - Param label: what a settings screen calls it, or null for the key.
    /// - Returns: its number, or `kNone` when the key does not start with `input.` or the table is full.
    /// - Ownership: the texts are borrowed for as long as the registry lives (use literals).
    /// - Fails: returns `kNone`.
    u32 Add(const char* key, const char* bindings, const char* label = nullptr);

    /// Registers a setting for every action.
    ///
    /// - Param registry: where.
    /// - Fails: an action whose setting cannot be registered keeps its default bindings, with a logged error.
    /// - Ownership: the registry borrows the keys and defaults given to `Add`.
    void Register(settings::Registry* registry);

    /// Reads the bindings from the settings, when they changed since the last read.
    ///
    /// - Param settings: the settings of the registry given to `Register`.
    /// - Fails: a name that is no key or button is left out, with a logged error.
    void Read(settings::Settings& settings);

    /// The number of actions.
    ///
    /// - Fails: never.
    u32 Count() const { return static_cast<u32>(actions_.Size()); }
    /// An action's name: its key without `input.`.
    ///
    /// - Param action: below `Count`.
    /// - Returns: the name.
    /// - Aborts: `action` is out of range.
    StringView Name(u32 action) const;
    /// What an action is bound to now.
    ///
    /// - Param action: a number `Add` gave.
    /// - Returns: its bindings; none for `kNone`.
    /// - Ownership: views the table; good until the next `Read`.
    /// - Fails: never.
    Span<const os::InputBinding> Bindings(u32 action) const;
    /// Counts the reads that changed a binding, so that a copy of them (a script's input map) knows to be made again.
    ///
    /// - Fails: never.
    u32 Version() const { return version_; }

    /// Whether something bound to the action is held.
    ///
    /// - Param action: a number `Add` gave.
    /// - Param input: the input a hook was given.
    /// - Returns: false for `kNone`.
    /// - Fails: never.
    bool Down(u32 action, const Input& input) const;
    /// Whether something bound to the action was pressed since this kind of hook last ran.
    ///
    /// - Param action: a number `Add` gave.
    /// - Param input: the input a hook was given.
    /// - Returns: false for `kNone`.
    /// - Fails: never.
    bool Pressed(u32 action, const Input& input) const;
    /// Whether something bound to the action was released since this kind of hook last ran, and nothing bound to it is
    /// still held.
    ///
    /// - Param action: a number `Add` gave.
    /// - Param input: the input a hook was given.
    /// - Returns: false for `kNone`.
    /// - Fails: never.
    bool Released(u32 action, const Input& input) const;
    /// Two actions as one axis.
    ///
    /// - Param negative: the action of -1.
    /// - Param positive: the action of +1.
    /// - Param input: the input a hook was given.
    /// - Returns: -1, 0 or 1; both held give 0.
    /// - Fails: never.
    f32 Axis(u32 negative, u32 positive, const Input& input) const
    {
        return (Down(positive, input) ? 1.0f : 0.0f) - (Down(negative, input) ? 1.0f : 0.0f);
    }

private:
    struct Action
    {
        const char* key = nullptr;
        const char* defaults = nullptr;
        const char* label = nullptr;
        settings::SettingId id;  // invalid when not registered: the defaults stay
        Vector<os::InputBinding> bindings;
    };
    void Parse(Action& action, StringView text);

    Vector<Action> actions_;
    u64 seen_ = ~0ull;  // the generation of the last snapshot read
    u32 version_ = 0;
};

}  // namespace vse::app
