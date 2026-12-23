#include "app/input_actions.h"

#include "log/assert.h"
#include "log/log.h"
#include "string/string.h"

namespace vse::app
{
namespace
{

LogChannel g_input_channel("input");

constexpr StringView kPrefix("input.", 6);

bool Same(const Vector<os::InputBinding>& a, const Vector<os::InputBinding>& b)
{
    if (a.Size() != b.Size())
    {
        return false;
    }
    for (usize i = 0; i < a.Size(); ++i)
    {
        if (a[i].kind != b[i].kind || a[i].key != b[i].key || a[i].buttons != b[i].buttons)
        {
            return false;
        }
    }
    return true;
}

}  // namespace

u32 InputActions::Add(const char* key, const char* bindings, const char* label)
{
    const StringView name(key);
    if (actions_.Size() >= kMaxActions || name.Length() <= kPrefix.Length() || !name.StartsWith(kPrefix))
    {
        return kNone;
    }
    Action action;
    action.key = key;
    action.defaults = bindings;
    action.label = label;
    Parse(action, StringView(bindings));
    actions_.Push(Move(action));
    return Count() - 1;
}

void InputActions::Register(settings::Registry* registry)
{
    for (Action& action : actions_)
    {
        settings::SettingDesc desc = settings::MakeText(action.key, action.defaults);
        desc.description = "what the action is bound to: key names and mouse_left, mouse_right, ..., comma separated";
        desc.group = "input";
        desc.label = action.label;
        action.id = registry->Register(desc);
        if (!action.id.IsValid())
        {
            Log(g_input_channel, LogVerbosity::Error, "an input action's setting cannot be registered");
        }
    }
}

void InputActions::Parse(Action& action, StringView text)
{
    action.bindings.Clear();
    usize start = 0;
    for (usize i = 0; i <= text.Length(); ++i)
    {
        if (i < text.Length() && text[i] != ',')
        {
            continue;
        }
        usize first = start;
        usize last = i;
        start = i + 1;
        while (first < last && text[first] == ' ')
        {
            ++first;
        }
        while (last > first && text[last - 1] == ' ')
        {
            --last;
        }
        if (first == last)
        {
            continue;
        }
        os::InputBinding binding;
        if (os::BindingFromName(text.Substring(first, last - first), &binding) &&
            action.bindings.Size() < os::kMaxActionBindings)
        {
            action.bindings.Push(binding);
        }
        else
        {
            String<HeapAllocator> message(HeapAllocator::Default(),
                                          StringView("a binding left out (no such key or button, or too many) of "));
            message.Append(action.key);
            Log(g_input_channel, LogVerbosity::Error, message.View());
        }
    }
}

void InputActions::Read(settings::Settings& settings)
{
    const SharedPtr<const settings::SettingsSnapshot> snapshot = settings.Snapshot();
    if (snapshot->generation == seen_)
    {
        return;
    }
    seen_ = snapshot->generation;
    bool changed = false;
    for (Action& action : actions_)
    {
        if (!action.id.IsValid())
        {
            continue;
        }
        Vector<os::InputBinding> before;
        for (const os::InputBinding& b : action.bindings)
        {
            before.Push(b);
        }
        Parse(action, snapshot->Get(action.id).AsText());
        changed = changed || !Same(before, action.bindings);
    }
    version_ += changed ? 1u : 0u;
}

StringView InputActions::Name(u32 action) const
{
    ENGINE_ASSERT(action < Count(), "no such action");
    const StringView key(actions_[action].key);
    return key.Substring(kPrefix.Length());
}

Span<const os::InputBinding> InputActions::Bindings(u32 action) const
{
    if (action >= Count())
    {
        return Span<const os::InputBinding>();
    }
    return Span<const os::InputBinding>(actions_[action].bindings.Data(), actions_[action].bindings.Size());
}

bool InputActions::Down(u32 action, const Input& input) const
{
    for (const os::InputBinding& b : Bindings(action))
    {
        if (b.kind == os::InputBinding::kKey ? input.state.keyboard.IsDown(b.key) : input.state.IsMouseDown(b.buttons))
        {
            return true;
        }
    }
    return false;
}

bool InputActions::Pressed(u32 action, const Input& input) const
{
    for (const os::InputBinding& b : Bindings(action))
    {
        if (b.kind == os::InputBinding::kKey ? input.edges.Pressed(b.key) : input.edges.MousePressed(b.buttons))
        {
            return true;
        }
    }
    return false;
}

bool InputActions::Released(u32 action, const Input& input) const
{
    for (const os::InputBinding& b : Bindings(action))
    {
        if (b.kind == os::InputBinding::kKey ? input.edges.Released(b.key) : input.edges.MouseReleased(b.buttons))
        {
            return !Down(action, input);
        }
    }
    return false;
}

}  // namespace vse::app
