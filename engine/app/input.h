#pragma once

//! What a program reads of the keyboard and mouse: what is down, and what went down or up since it last looked.

#include "platform/input.h"
#include "platform/input_event.h"
#include "types.h"

namespace vse::app
{

/// The presses, releases and movement gathered since they were last handed over.
///
/// A key pressed and released between two polls is both pressed and released here, though it was never down when
/// looked at.
///
/// - Thread-safety: thread-compatible.
class InputEdges
{
public:
    /// Whether a key went down (an auto-repeat does not count).
    ///
    /// - Param key: the key.
    /// - Fails: never.
    bool Pressed(os::Key key) const { return Test(pressed_, key); }
    /// Whether a key went up.
    ///
    /// - Param key: the key.
    /// - Fails: never.
    bool Released(os::Key key) const { return Test(released_, key); }
    /// Whether a mouse button went down.
    ///
    /// - Param button: an `os::MouseButtonBit`.
    /// - Fails: never.
    bool MousePressed(u32 button) const { return (mouse_pressed_ & button) != 0; }
    /// Whether a mouse button went up.
    ///
    /// - Param button: an `os::MouseButtonBit`.
    /// - Fails: never.
    bool MouseReleased(u32 button) const { return (mouse_released_ & button) != 0; }
    /// The wheel's turn to the right, in notches.
    ///
    /// - Fails: never.
    f64 ScrollX() const { return scroll_x_; }
    /// The wheel's turn downwards, in notches.
    ///
    /// - Fails: never.
    f64 ScrollY() const { return scroll_y_; }
    /// The motion to the right of a locked pointer, in device units.
    ///
    /// - Fails: never.
    f64 MotionX() const { return motion_x_; }
    /// The motion downwards of a locked pointer, in device units.
    ///
    /// - Fails: never.
    f64 MotionY() const { return motion_y_; }

    /// Gathers one event.
    ///
    /// - Param event: the event; one that is no input is ignored.
    /// - Fails: never.
    void Add(const os::InputEvent& event);
    /// Forgets everything gathered.
    ///
    /// - Fails: never.
    void Clear() { *this = InputEdges(); }

private:
    static bool Test(const u64* bits, os::Key key)
    {
        const usize i = static_cast<usize>(key);
        return i < os::KeyboardState::kKeyCount && (bits[i / 64] >> (i % 64) & 1u) != 0;
    }

    u64 pressed_[2] = {0, 0};
    u64 released_[2] = {0, 0};
    u32 mouse_pressed_ = 0;
    u32 mouse_released_ = 0;
    f64 scroll_x_ = 0.0;
    f64 scroll_y_ = 0.0;
    f64 motion_x_ = 0.0;
    f64 motion_y_ = 0.0;
};

/// The input a hook is given.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: views the application's; good for the hook's duration.
struct Input
{
    const os::InputState& state;  ///< What is down now, and where the pointer is.
    const InputEdges& edges;      ///< What happened since this kind of hook last ran.
};

}  // namespace vse::app
