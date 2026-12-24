// The game's screens: the menus by pointer and keyboard at one and two times the content scale, the HUD, and what
// each screen asks of the program.
#include "game_rig.h"
#include "game_ui.h"
#include "io/path.h"
#include "settings/desc.h"
#include "settings/registry.h"
#include "settings/settings.h"
#include "temp_dir.h"
#include "ui/widgets/label.h"
#include "ui/layout.h"
#include "ui/settings_view.h"
#include "ui/testing/harness.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;
using game::Screen;
using game::UiCommand;

namespace
{

const char* const kUiViews[] = {"top_down", "first_person"};

struct UiRig
{
    settings::Registry registry;
    settings::SettingId view;
    io_test::TempDir dir;
    settings::Settings settings{Register()};
    ui::Harness harness;
    UniquePtr<game::GameUi> screens;

    // A window of 960 by 540 pixels at `scale`.
    explicit UiRig(f32 scale = 1.0f)
        : harness(960.0f / scale, 540.0f / scale, scale, StringView(GAME_ASSETS_DIR "/fonts/Kenney Future.ttf"))
    {
        REQUIRE(harness.Valid());
        const io::Path user = dir.Path().Join("user.cfg");
        settings::LoadOptions options;
        options.app_name = "game-test";
        options.user_file = &user;
        options.use_environment = false;
        options.use_policy = false;
        settings.Load(options);
        auto root = MakeUnique<ui::AnchorLayout>(StringView("app root"));
        ui::LayoutProps fill;
        fill.fill_parent = true;
        root->SetProps(fill);
        ui::Widget* added = harness.GetSurface().Root()->AddChild(UniquePtr<ui::Widget>(root.Release()));
        screens = MakeUnique<game::GameUi>(harness.GetSurface(), *added, &settings, nullptr, nullptr);
        harness.Advance(0);
    }

    settings::Registry& Register()
    {
        view = registry.Register(settings::MakeEnum("game.view", kUiViews, 2, 0));
        registry.Register(settings::MakeFloat("game.sound_volume", 1.0, 0.0, 1.0));
        registry.Register(settings::MakeBool("renderer.fullscreen", false));
        registry.Register(settings::MakeText("renderer.antialiasing", "smaa"));
        registry.Register(settings::MakeText("input.forward", "w"));
        return registry;
    }

    void Show(Screen screen)
    {
        screens->Show(screen);
        harness.Advance(0);
    }

    // A menu is not under the surface's root: it is looked for in the menu that is up.
    ui::Widget* Find(const char* name)
    {
        ui::Widget* found = screens->Menu() != nullptr ? screens->Menu()->FindByName(StringView(name)) : nullptr;
        return found != nullptr ? found : harness.Find(StringView(name));
    }

    ui::Rect RectOf(const char* name)
    {
        ui::Widget* widget = Find(name);
        REQUIRE(widget != nullptr);
        return widget->Bounds();
    }

    void Click(const char* name)
    {
        const ui::Rect r = RectOf(name);
        harness.Click(r.x + r.w / 2, r.y + r.h / 2);
        harness.Advance(0);
    }

    void Press(ui::Key key)
    {
        harness.Key(key);
        harness.Advance(0);
    }

    bool Inside(const char* name)
    {
        const ui::Rect r = RectOf(name);
        return r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0 && r.x + r.w <= harness.GetSurface().Width() &&
               r.y + r.h <= harness.GetSurface().Height();
    }

    bool Seen(const char* name)
    {
        ui::Widget* widget = harness.Find(StringView(name));
        while (widget != nullptr && widget->Visible())
        {
            widget = widget->Parent();
        }
        return harness.Find(StringView(name)) != nullptr && widget == nullptr;
    }
};

}  // namespace

TEST_CASE("Game: the menus fit and are clicked at one and two times the content scale", "[game][ui]")
{
    for (const f32 scale : {1.0f, 2.0f})
    {
        INFO("scale " << scale);
        UiRig rig(scale);
        rig.Show(Screen::Title);
        CHECK(rig.screens->Blocking());
        for (const char* name : {"play", "settings", "quit"})
        {
            INFO(name);
            CHECK(rig.Inside(name));
        }
        CHECK(rig.RectOf("title").h > 30.0f);  // larger than the buttons' text
        rig.Click("play");
        CHECK(rig.screens->Current() == Screen::Playing);
        CHECK(rig.screens->TakeCommand() == UiCommand::Play);
        CHECK(rig.screens->TakeCommand() == UiCommand::None);
        CHECK(rig.Find("play") == nullptr);
        rig.Show(Screen::Paused);
        for (const char* name : {"resume", "save", "load", "settings", "restart", "quit"})
        {
            INFO(name);
            CHECK(rig.Inside(name));
        }
        rig.Click("settings");
        CHECK(rig.screens->Current() == Screen::Settings);
        CHECK(rig.Inside("back"));
        CHECK(rig.Inside("scroll"));
        rig.Click("back");
        CHECK(rig.screens->Current() == Screen::Paused);
        rig.Click("quit");
        CHECK(rig.screens->TakeCommand() == UiCommand::Quit);
    }
}

TEST_CASE("Game: the menus work by the keyboard", "[game][ui]")
{
    UiRig rig;
    rig.Show(Screen::Paused);
    rig.Press(ui::Key::Down);
    rig.Press(ui::Key::Down);
    rig.Press(ui::Key::Down);
    rig.Press(ui::Key::Enter);  // the fourth button, past Save and Load
    CHECK(rig.screens->Current() == Screen::Settings);
    rig.Press(ui::Key::Escape);
    CHECK(rig.screens->Current() == Screen::Paused);
    rig.Press(ui::Key::Escape);
    CHECK(rig.screens->Current() == Screen::Playing);
    rig.Show(Screen::Paused);
    rig.Press(ui::Key::Up);  // round to the last
    rig.Press(ui::Key::Enter);
    CHECK(rig.screens->TakeCommand() == UiCommand::Quit);
    // The end screens: Enter plays again.
    for (const Screen end : {Screen::Won, Screen::Lost})
    {
        rig.Show(end);
        rig.Press(ui::Key::Escape);
        CHECK(rig.screens->Current() == end);  // there is nothing to go back to
        rig.Press(ui::Key::Enter);
        CHECK(rig.screens->Current() == Screen::Playing);
        CHECK(rig.screens->TakeCommand() == UiCommand::Restart);
    }
}

TEST_CASE("Game: the menus offer saving, and loading where there is a save", "[game][ui]")
{
    for (const f32 scale : {1.0f, 2.0f})
    {
        INFO("scale " << scale);
        UiRig small(scale);
        small.screens->SetHasSave(true);
        small.screens->SetNotice(StringView("Save is damaged or old"));
        for (const Screen screen : {Screen::Title, Screen::Paused, Screen::Lost})
        {
            small.Show(screen);
            CHECK(small.Inside("menu"));
            CHECK(small.Inside("menu notice"));
        }
    }
    UiRig rig;
    rig.Show(Screen::Title);
    CHECK(rig.Find("load") == nullptr);
    rig.Show(Screen::Lost);
    CHECK(rig.Find("load") == nullptr);
    rig.screens->SetHasSave(true);
    rig.Show(Screen::Title);
    REQUIRE(rig.Inside("load"));  // "Continue"
    CHECK(rig.Inside("play"));
    rig.Click("load");
    CHECK(rig.screens->TakeCommand() == UiCommand::Load);
    CHECK(rig.screens->Current() == Screen::Title);  // the program shows the level when it has it
    rig.Show(Screen::Lost);
    rig.Click("load");
    CHECK(rig.screens->TakeCommand() == UiCommand::Load);
    rig.Show(Screen::Paused);
    rig.Click("save");
    CHECK(rig.screens->TakeCommand() == UiCommand::Save);
    CHECK(rig.screens->Current() == Screen::Paused);
    // What came of it is said on the menu, and on the HUD behind it.
    rig.screens->SetNotice(StringView("Game saved"));
    rig.harness.Advance(0);
    CHECK(static_cast<ui::Label*>(rig.Find("menu notice"))->GetText() == StringView("Game saved"));
    CHECK(rig.Inside("menu notice"));  // said after the menu was up: there is room for it
    CHECK(static_cast<ui::Label*>(rig.harness.Find(StringView("notice")))->GetText() == StringView("Game saved"));
    rig.screens->SetNotice(StringView("Save is damaged or old"));
    rig.harness.Advance(0);
    const ui::Rect panel = rig.RectOf("menu");
    const ui::Rect said = rig.RectOf("menu notice");
    CHECK(said.h > 10.0f);
    ui::Constraints any;
    CHECK(rig.Find("menu notice")->MeasureTotal(any).w <= said.w + 0.5f);  // none of it cut off
    CHECK(said.x >= panel.x);
    CHECK(said.x + said.w <= panel.x + panel.w);
    rig.Show(Screen::Playing);
    CHECK(rig.Inside("notice"));
}

TEST_CASE("Game: the settings screen offers the view, the volumes, anti-aliasing and the keys", "[game][ui]")
{
    UiRig rig;
    rig.Show(Screen::Title);
    rig.Click("settings");
    const auto rows = [&rig](const char* prefix)
    {
        auto* view = static_cast<ui::SettingsView*>(rig.Find(prefix));
        REQUIRE(view != nullptr);
        return view->RowCount();
    };
    CHECK(rows("game.") == 2);
    CHECK(rows("renderer.fullscreen") == 1);
    CHECK(rows("renderer.antialiasing") == 1);
    CHECK(rows("input.") == 1);
    rig.Press(ui::Key::Escape);
    CHECK(rig.screens->Current() == Screen::Title);
}

TEST_CASE("Game: Escape leaves the settings from whichever control has the focus", "[game][ui]")
{
    UiRig rig;
    for (u32 tabs = 0; tabs < 12; ++tabs)
    {
        INFO("after " << tabs << " tabs");
        rig.Show(Screen::Title);
        rig.Show(Screen::Settings);
        for (u32 i = 0; i < tabs; ++i)
        {
            rig.Press(ui::Key::Tab);
        }
        rig.Press(ui::Key::Escape);
        CHECK(rig.screens->Current() == Screen::Title);
    }
}

TEST_CASE("Game: the HUD shows its reticle from above and its crosshair in first person", "[game][ui]")
{
    UiRig rig;
    game::HudState hud;
    hud.health = 73;
    hud.weapon = StringView("Rifle  12");
    hud.objective = StringView("Hold out  12");
    hud.pointer_inside = true;
    hud.pointer = ui::Point{100.0f, 200.0f};
    const auto show = [&]
    {
        rig.screens->SetHud(hud);
        rig.harness.Advance(0);
    };
    show();
    CHECK(rig.Seen("reticle"));
    CHECK_FALSE(rig.Seen("crosshair"));
    const ui::Rect at = rig.RectOf("reticle");
    CHECK(at.x + at.w / 2 == 100.0f);
    CHECK(at.y + at.h / 2 == 200.0f);
    // The aim is under the pointer and takes nothing from the game.
    CHECK(rig.harness.GetSurface().WidgetAt(hud.pointer) != rig.harness.Find(StringView("reticle")));
    // The system's pointer is not drawn over it.
    ui::Event move;
    move.type = ui::EventType::PointerMove;
    move.position = hud.pointer;
    rig.harness.GetSurface().Post(move);
    rig.harness.Advance(0);
    CHECK(rig.harness.GetSurface().RequestedCursor() == os::CursorShape::Hidden);
    CHECK(rig.Inside("health"));
    CHECK(rig.Inside("weapon"));
    CHECK(rig.Inside("objective"));
    const ui::Rect goal = rig.RectOf("objective");
    CHECK(Abs(goal.x + goal.w / 2 - 480.0f) < 1.0f);
    hud.pointer_inside = false;
    show();
    CHECK_FALSE(rig.Seen("reticle"));
    CHECK(rig.harness.GetSurface().RequestedCursor() == os::CursorShape::Arrow);
    hud.first_person = true;
    show();
    CHECK(rig.Seen("crosshair"));
    const ui::Rect cross = rig.RectOf("crosshair");
    CHECK(cross.x + cross.w / 2 == 480.0f);
    CHECK(cross.y + cross.h / 2 == 270.0f);
    rig.Show(Screen::Paused);
    show();
    CHECK_FALSE(rig.Seen("crosshair"));
    CHECK(rig.Seen("health"));
    rig.Show(Screen::Title);
    CHECK_FALSE(rig.Seen("health"));
}

TEST_CASE("Game: a menu stays in the middle of a resized window", "[game][ui]")
{
    UiRig rig;
    rig.Show(Screen::Paused);
    rig.harness.GetSurface().Resize(1600.0f, 900.0f, 1.0f);
    rig.screens->Update();
    rig.harness.Advance(0);
    const ui::Rect menu = rig.screens->Menu()->Bounds();
    CHECK(Abs(menu.x + menu.w / 2 - 800.0f) < 1.0f);
    CHECK(Abs(menu.y + menu.h / 2 - 450.0f) < 1.0f);
}

TEST_CASE("Game: the HUD says what E would do where the player stands", "[game][ui]")
{
    GameRig rig;
    REQUIRE(rig.Load());
    game::PlayerControls none;
    rig.world.Tick(none, 1.0 / 60.0, 16'666'667, nullptr);
    CHECK(rig.world.UsePrompt().Length() == 0);
    rig.world.PlacePlayer(Vec3(-35.0f, 0.0f, 0.0f));
    CHECK(rig.world.UsePrompt() == StringView("E  take the access code"));
    none.use = true;
    rig.world.Tick(none, 1.0 / 60.0, 16'666'667, nullptr);
    none.use = false;
    for (u32 i = 0; i < 4; ++i)
    {
        rig.world.Tick(none, 1.0 / 60.0, 16'666'667, nullptr);
    }
    CHECK(rig.world.UsePrompt().Length() == 0);
    rig.world.PlacePlayer(Vec3(0.0f, 0.0f, -29.0f));
    CHECK(rig.world.UsePrompt() == StringView("E  start the reactor"));
}

TEST_CASE("Game: the settings screen keeps its place when the window is resized", "[game][ui]")
{
    UiRig rig;
    rig.harness.GetSurface().Resize(960.0f, 320.0f, 1.0f);  // short: the settings have to scroll
    rig.screens->Update();
    rig.Show(Screen::Settings);
    rig.harness.Advance(0);
    auto* scroll = static_cast<ui::ScrollView*>(rig.Find("scroll"));
    REQUIRE(scroll != nullptr);
    auto* audio = static_cast<ui::SettingsView*>(rig.Find("input."));
    REQUIRE(audio != nullptr);
    scroll->SetOffset(ui::Point{0.0f, 40.0f});
    rig.harness.Advance(0);
    REQUIRE(scroll->Offset().y == 40.0f);
    ui::Widget* back = rig.Find("back");
    rig.harness.GetSurface().SetFocus(back);
    rig.harness.GetSurface().Resize(1000.0f, 340.0f, 1.0f);
    rig.screens->Update();
    rig.harness.Advance(0);
    rig.screens->Update();  // the next frame's, after the new menu's layout
    rig.harness.Advance(0);
    auto* rebuilt = static_cast<ui::ScrollView*>(rig.Find("scroll"));
    REQUIRE(rebuilt != nullptr);
    CHECK(rebuilt->Offset().y == 40.0f);
    CHECK(rig.harness.GetSurface().Focus() == rig.Find("back"));
}
