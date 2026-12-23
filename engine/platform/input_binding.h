#pragma once

//! What can be bound to a named action: the names of keys and mouse buttons, and a binding of either.

#include "platform/input.h"
#include "string_view.h"
#include "types.h"

namespace vse::os
{

/// A key or mouse buttons an action is bound to.
///
/// - Thread-safety: thread-compatible plain data.
struct InputBinding
{
    static constexpr u32 kKey = 0;    ///< `key` is bound.
    static constexpr u32 kMouse = 1;  ///< `buttons` are bound.

    u32 kind = kKey;         ///< `kKey` or `kMouse`.
    Key key = Key::Unknown;  ///< The key, when `kind` is `kKey`.
    u32 buttons = 0;         ///< The `MouseButton` bits, when `kind` is `kMouse`.

    /// A binding of one key.
    ///
    /// - Param key: the key.
    /// - Returns: the binding.
    /// - Fails: never.
    static InputBinding OfKey(Key key)
    {
        InputBinding b;
        b.kind = kKey;
        b.key = key;
        return b;
    }
    /// A binding of mouse buttons.
    ///
    /// - Param buttons: `MouseButton` bits.
    /// - Returns: the binding.
    /// - Fails: never.
    static InputBinding OfMouse(u32 buttons)
    {
        InputBinding b;
        b.kind = kMouse;
        b.buttons = buttons;
        return b;
    }
};

/// The most bindings one action has.
inline constexpr u32 kMaxActionBindings = 8;

/// The names of the keys, in the order of `Key`: lower case, as bindings and scripts write them.
inline constexpr const char* kKeyNames[] = {
    "unknown",   "a",          "b",          "c",         "d",         "e",           "f",
    "g",         "h",          "i",          "j",         "k",         "l",           "m",
    "n",         "o",          "p",          "q",         "r",         "s",           "t",
    "u",         "v",          "w",          "x",         "y",         "z",           "0",
    "1",         "2",          "3",          "4",         "5",         "6",           "7",
    "8",         "9",          "f1",         "f2",        "f3",        "f4",          "f5",
    "f6",        "f7",         "f8",         "f9",        "f10",       "f11",         "f12",
    "escape",    "enter",      "tab",        "backspace", "space",     "insert",      "delete",
    "home",      "end",        "pageup",     "pagedown",  "left",      "right",       "up",
    "down",      "leftshift",  "rightshift", "leftctrl",  "rightctrl", "leftalt",     "rightalt",
    "leftsuper", "rightsuper", "capslock",   "minus",     "equals",    "leftbracket", "rightbracket",
    "backslash", "semicolon",  "apostrophe", "grave",     "comma",     "period",      "slash"};
static_assert(sizeof(kKeyNames) / sizeof(kKeyNames[0]) == static_cast<usize>(Key::Count), "a name for every key");

/// The key a name stands for.
///
/// - Param name: a name of `kKeyNames`, but `unknown`.
/// - Param out: receives the key; unchanged on failure.
/// - Returns: whether there is such a key.
/// - Fails: returns false, as described.
inline bool KeyFromName(StringView name, Key* out)
{
    for (usize i = 1; i < static_cast<usize>(Key::Count); ++i)
    {
        if (name == StringView(kKeyNames[i]))
        {
            *out = static_cast<Key>(i);
            return true;
        }
    }
    return false;
}

/// The binding a name stands for: a key's name, or `mouse_left`, `mouse_right`, `mouse_middle`, `mouse_back`,
/// `mouse_forward`.
///
/// - Param name: the name.
/// - Param out: receives the binding; unchanged on failure.
/// - Returns: whether the name is one of these.
/// - Fails: returns false, as described.
inline bool BindingFromName(StringView name, InputBinding* out)
{
    const char* const mouse[] = {"mouse_left", "mouse_right", "mouse_middle", "mouse_back", "mouse_forward"};
    for (u32 i = 0; i < 5; ++i)
    {
        if (name == StringView(mouse[i]))
        {
            *out = InputBinding::OfMouse(1u << i);
            return true;
        }
    }
    Key key = Key::Unknown;
    if (!KeyFromName(name, &key))
    {
        return false;
    }
    *out = InputBinding::OfKey(key);
    return true;
}

}  // namespace vse::os
