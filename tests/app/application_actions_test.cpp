// Named input actions and mouse look in an application: bindings from settings, presses acting once, several bindings,
// and the look let go by a menu and by the focus.
#include "app/application.h"
#include "app/input_actions.h"
#include "cstr/format.h"
#include "platform/input_binding.h"
#include "script_media/input_snapshot.h"
#include "catch_engine_types.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

struct ActionStep
{
    Vector<os::InputEvent> events;
    bool menu = false;  // the layer blocks from this frame
};

struct ActionScript final : app::InputSource
{
    Vector<ActionStep> steps;
    usize next = 0;
    bool menu = false;

    bool Poll(os::InputState* state, Vector<os::InputEvent>* events) override
    {
        if (next < steps.Size())
        {
            menu = steps[next].menu;
            for (const os::InputEvent& e : steps[next].events)
            {
                if (e.type == os::InputEventType::KeyDown || e.type == os::InputEventType::KeyUp)
                {
                    state->keyboard.SetDown(e.key, e.type == os::InputEventType::KeyDown);
                }
                if (e.type == os::InputEventType::PointerButton)
                {
                    state->mouse_buttons = e.down ? state->mouse_buttons | e.button : state->mouse_buttons & ~e.button;
                }
                events->Push(e);
            }
        }
        ++next;
        return true;
    }
    void Add(const os::InputEvent& e)
    {
        ActionStep step;
        step.events.Push(e);
        step.menu = steps.Size() != 0 && steps[steps.Size() - 1].menu;
        steps.Push(Move(step));
    }
    void Menu(bool open)
    {
        ActionStep step;
        step.menu = open;
        steps.Push(Move(step));
    }
};

os::InputEvent ActionKey(os::Key key, bool down)
{
    os::InputEvent e;
    e.type = down ? os::InputEventType::KeyDown : os::InputEventType::KeyUp;
    e.key = key;
    return e;
}

os::InputEvent ActionFocus(bool on)
{
    os::InputEvent e;
    e.type = on ? os::InputEventType::FocusGained : os::InputEventType::FocusLost;
    return e;
}

struct MenuLayer final : app::Layer
{
    const ActionScript* script = nullptr;
    bool Takes(const os::InputEvent&) override { return false; }
    void Update(f64) override {}
    void Filter(os::InputState*) override {}
    bool Blocks() const override { return script->menu; }
};

struct ActionProgram : app::Application
{
    using app::Application::Application;

    u32 jump = app::InputActions::kNone;
    u32 left = app::InputActions::kNone;
    u32 right = app::InputActions::kNone;
    MenuLayer menu;
    u32 jumps = 0;     // presses
    u32 releases = 0;  // releases
    u32 held = 0;      // frames with `jump` held
    f32 axis_sum = 0.0f;
    Vector<bool> look;  // `MouseLook` each frame

    bool clash = false;  // a setting of another type already has an action's key

    void OnActions(app::InputActions& actions) override
    {
        if (clash)
        {
            actions.Add("input.jump", "space");
        }
        jump = actions.Add("input.jump", "space");
        left = actions.Add("input.left", "a, left");
        right = actions.Add("input.right", "d,right");
    }
    bool OnStart() override
    {
        menu.script = static_cast<ActionScript*>(Description().input_source);
        SetLayer(&menu);
        SetMouseLook(true);
        return true;
    }
    void OnInput(const app::Input& input) override
    {
        jumps += Actions().Pressed(jump, input) ? 1 : 0;
        releases += Actions().Released(jump, input) ? 1 : 0;
        held += Actions().Down(jump, input) ? 1 : 0;
        axis_sum += Actions().Axis(left, right, input);
        look.Push(MouseLook());
    }
};

app::ApplicationDesc ActionDesc(ActionScript* script)
{
    app::ApplicationDesc desc;
    desc.name = "application_actions_test";
    desc.drawing = app::DrawingLevel::None;
    desc.headless_option = true;
    desc.input_source = script;
    return desc;
}

int RunActions(ActionProgram& program, ActionScript& script, const char* extra = nullptr)
{
    String<HeapAllocator> frames(HeapAllocator::Default(), StringView("--frames="));
    char count[24];
    FormatTo(count, sizeof(count), "%zu", script.steps.Size());
    frames.Append(StringView(count));
    char* argv[] = {const_cast<char*>("actions"), const_cast<char*>("--headless"), const_cast<char*>(frames.CStr()),
                    const_cast<char*>(extra)};
    return program.Main(extra == nullptr ? 3 : 4, argv);
}

}  // namespace

TEST_CASE("InputActions: the default bindings act once per press, on keys and on an axis", "[app]")
{
    ActionScript script;
    script.Add(ActionKey(os::Key::Space, true));
    script.steps.Push(ActionStep());
    script.Add(ActionKey(os::Key::Space, false));
    script.Add(ActionKey(os::Key::Left, true));
    script.Add(ActionKey(os::Key::D, true));
    ActionProgram program(ActionDesc(&script));
    REQUIRE(RunActions(program, script) == 0);
    CHECK(program.jumps == 1);
    CHECK(program.releases == 1);
    CHECK(program.held == 2);
    CHECK(program.axis_sum == -1.0f);  // one frame of left, one of both
}

TEST_CASE("InputActions: --set rebinds, to a mouse button too", "[app]")
{
    ActionScript script;
    script.Add(ActionKey(os::Key::Space, true));
    os::InputEvent click;
    click.type = os::InputEventType::PointerButton;
    click.button = os::kMouseRight;
    click.down = true;
    script.Add(click);
    click.down = false;
    script.Add(click);
    ActionProgram program(ActionDesc(&script));
    REQUIRE(RunActions(program, script, "--set=input.jump=mouse_right,nosuchkey") == 0);
    CHECK(program.jumps == 1);
    CHECK(program.held == 1);
    REQUIRE(program.Actions().Bindings(program.jump).Size() == 1);
    CHECK(program.Actions().Name(program.jump) == StringView("jump"));
}

TEST_CASE("InputActions: a release while another binding is held is no release", "[app]")
{
    ActionScript script;
    script.Add(ActionKey(os::Key::Space, true));
    script.Add(ActionKey(os::Key::Enter, true));
    script.Add(ActionKey(os::Key::Space, false));
    script.Add(ActionKey(os::Key::Enter, false));
    ActionProgram program(ActionDesc(&script));
    REQUIRE(RunActions(program, script, "--set=input.jump=space,enter") == 0);
    CHECK(program.releases == 1);
}

TEST_CASE("Application: mouse look is let go by a blocking layer and by losing the focus", "[app]")
{
    ActionScript script;
    script.steps.Push(ActionStep());
    script.Menu(true);
    script.Menu(false);
    script.Add(ActionFocus(false));
    script.steps.Push(ActionStep());
    script.Add(ActionFocus(true));
    ActionProgram program(ActionDesc(&script));
    REQUIRE(RunActions(program, script) == 0);
    // One frame more than the script has steps: the first runs no tick.
    const bool wanted[] = {true, false, true, false, false, true, true};
    REQUIRE(program.look.Size() == 7);
    for (usize i = 0; i < 7; ++i)
    {
        CHECK(program.look[i] == wanted[i]);
    }
}

TEST_CASE("InputActions: a script's input map made from them sees the same actions, rebound ones too", "[app]")
{
    ActionScript script;
    script.steps.Push(ActionStep());
    ActionProgram program(ActionDesc(&script));
    REQUIRE(RunActions(program, script, "--set=input.jump=enter") == 0);
    const app::InputActions& actions = program.Actions();
    script_media::InputMap map;
    for (u32 i = 0; i < actions.Count(); ++i)
    {
        REQUIRE(map.AddAction(actions.Name(i), actions.Bindings(i)));
    }
    os::InputState state;
    state.keyboard.SetDown(os::Key::Enter, true);
    script_media::InputSnapshot snapshot;
    snapshot.Capture(1, state, StringView(), map);
    script_media::ActionState jump;
    REQUIRE(snapshot.Action(StringView("jump"), &jump));
    CHECK(jump.pressed);
    map.Clear();
    CHECK(map.Actions().Size() == 0);
}

TEST_CASE("InputActions: an action whose setting cannot be registered keeps its defaults", "[app]")
{
    ActionScript script;
    script.Add(ActionKey(os::Key::Space, true));
    ActionProgram program(ActionDesc(&script));
    program.clash = true;  // `input.jump` twice: the second cannot be registered
    REQUIRE(RunActions(program, script, "--set=input.jump=enter") == 0);
    CHECK(program.Actions().Bindings(1).Size() == 1);
    CHECK(program.Actions().Bindings(1)[0].key == os::Key::Space);
}

TEST_CASE("InputActions: an unbound action is still an action of a script's map, and too many bindings are cut",
          "[app]")
{
    ActionScript script;
    script.steps.Push(ActionStep());
    ActionProgram program(ActionDesc(&script));
    REQUIRE(RunActions(program, script, "--set=input.jump=") == 0);
    script_media::InputMap map;
    CHECK(map.AddAction(program.Actions().Name(program.jump), program.Actions().Bindings(program.jump)));

    ActionProgram many(ActionDesc(&script));
    script.next = 0;
    REQUIRE(RunActions(many, script, "--set=input.jump=a,b,c,d,e,f,g,h,i,j") == 0);
    CHECK(many.Actions().Bindings(many.jump).Size() == os::kMaxActionBindings);
}
