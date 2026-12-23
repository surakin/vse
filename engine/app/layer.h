#pragma once

//! Something laid over a program: it sees the input first and keeps what it uses, such as a user interface.

#include "platform/input.h"
#include "platform/input_event.h"
#include "types.h"

namespace vse::app
{

/// What [[app::Application]] asks a layer over the program each frame; give it one with `Application::SetLayer`.
///
/// - Thread-safety: thread-compatible; called on the application's thread.
/// - Ownership: owns nothing by itself.
class Layer
{
public:
    /// Destroys the object.
    ///
    /// - Fails: never.
    virtual ~Layer() = default;
    /// Sees one event of the frame before the program does.
    ///
    /// - Param event: the event.
    /// - Returns: true to keep it: the program's `OnEvent` and input edges then do not get it.
    /// - Fails: never.
    virtual bool Takes(const os::InputEvent& event) = 0;
    /// Called once a frame, after the frame's events and before `OnInput`.
    ///
    /// - Param seconds: the real time since the last frame began.
    /// - Fails: never.
    virtual void Update(f64 seconds) = 0;
    /// Removes from what is held what the program must not see.
    ///
    /// - Param state: a copy of what is down, which the program is then given.
    /// - Fails: never.
    /// - Ownership: borrowed for the call.
    virtual void Filter(os::InputState* state) = 0;
    /// Whether the layer keeps the whole of the input now (a menu is open): the application gives up mouse look.
    ///
    /// - Returns: false unless overridden.
    /// - Fails: never.
    virtual bool Blocks() const { return false; }
};

}  // namespace vse::app
