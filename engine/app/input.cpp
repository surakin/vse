#include "app/input.h"

namespace vse::app
{

void InputEdges::Add(const os::InputEvent& event)
{
    const usize key = static_cast<usize>(event.key);
    switch (event.type)
    {
    case os::InputEventType::KeyDown:
        if (!event.repeat && key < os::KeyboardState::kKeyCount)
        {
            pressed_[key / 64] |= u64{1} << (key % 64);
        }
        break;
    case os::InputEventType::KeyUp:
        if (key < os::KeyboardState::kKeyCount)
        {
            released_[key / 64] |= u64{1} << (key % 64);
        }
        break;
    case os::InputEventType::PointerButton: (event.down ? mouse_pressed_ : mouse_released_) |= event.button; break;
    case os::InputEventType::Wheel:
        scroll_x_ += event.x;
        scroll_y_ += event.y;
        break;
    case os::InputEventType::RelativeMotion:
        motion_x_ += event.x;
        motion_y_ += event.y;
        break;
    default: break;
    }
}

}  // namespace vse::app
