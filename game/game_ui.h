#pragma once
// What the player sees over the game: the HUD with its reticle, and the title, pause, settings and end screens.
#include "containers/array.h"
#include "containers/vector.h"
#include "containers/unique_ptr.h"
#include "settings/settings.h"
#include "string/string.h"
#include "types.h"
#include "ui/surface.h"
#include "ui/theme.h"

namespace vse::ui
{
class Image;
class Label;
}  // namespace vse::ui

namespace game
{

using namespace vse;

// The images the program gives the UI's renderer, by these ids.
inline constexpr ui::ImageId kImageHealth = 1;
inline constexpr ui::ImageId kImageCrosshair = 2;
inline constexpr ui::ImageId kImageReticle = 3;

enum class Screen : u8
{
    Title,
    Playing,
    Paused,
    Settings,
    Won,
    Lost,
};

// What the player asked of the program.
enum class UiCommand : u8
{
    None,
    Play,     // from the title
    Restart,  // the level again
    Save,     // the program says how it went with `SetNotice`
    Load,     // the program shows the level when it has it
    Quit,
};

// What the HUD says, as of one tick.
struct HudState
{
    i32 health = 0;
    StringView weapon;  // "Rifle  12"
    StringView objective;
    StringView prompt;  // what E would do here; empty for nothing
    bool first_person = false;
    bool pointer_inside = false;
    ui::Point pointer;  // in the surface's units
};

// The widgets, and which screen is up. Every screen but `Playing` takes the input.
class GameUi
{
public:
    // `apply` gets the settings screen's changes, as `ui::SettingsView::SetApply` says. All is borrowed.
    GameUi(ui::Surface& surface, ui::Widget& root, settings::Settings* settings, settings::ApplyFn apply, void* user);
    ~GameUi();
    GameUi(const GameUi&) = delete;
    GameUi& operator=(const GameUi&) = delete;

    void Show(Screen screen);
    Screen Current() const { return screen_; }
    bool Blocking() const { return screen_ != Screen::Playing; }
    void SetHud(const HudState& hud);
    // Whether there is a saved game to offer on the title and the lost screen; set before the screen is shown.
    void SetHasSave(bool has_save) { has_save_ = has_save; }
    // A short message, on the HUD and on the menu that is up; empty for none.
    void SetNotice(StringView text);
    // The menu that is up, or null while playing.
    ui::Widget* Menu() const { return modal_; }
    // Writes the user's settings file if a setting changed; a failure is logged.
    void Save();
    // What was asked since the last call, once.
    UiCommand TakeCommand();
    // Once a frame: follows a resized surface.
    void Update();

private:
    class MenuPanel;

    void Open();
    void Close();
    void Back();  // from the settings to the screen they were opened from
    static void Clicked(void* user, ui::Widget* button);

    ui::Surface& surface_;
    ui::Widget& root_;
    settings::Settings* settings_;
    settings::ApplyFn apply_;
    void* apply_user_;
    ui::Theme title_theme_;
    ui::Widget* hud_ = nullptr;  // under the program's root
    ui::Label* health_ = nullptr;
    ui::Label* weapon_ = nullptr;
    ui::Label* objective_ = nullptr;
    ui::Label* prompt_ = nullptr;
    ui::Label* notice_ = nullptr;
    ui::Label* menu_notice_ = nullptr;  // of the menu that is up
    String<HeapAllocator> message_{HeapAllocator::Default()};
    bool has_save_ = false;
    ui::Image* crosshair_ = nullptr;
    ui::Image* reticle_ = nullptr;
    ui::Widget* modal_ = nullptr;  // owned by the surface
    Screen screen_ = Screen::Playing;
    Screen back_ = Screen::Title;
    UiCommand command_ = UiCommand::None;
    static constexpr Array<const char*, 4> kSettingsPrefixes{"game.", "renderer.fullscreen", "renderer.antialiasing",
                                                             "input."};
    struct Place
    {
        ui::Point scroll{0.0f, 0.0f};
        Array<bool, kSettingsPrefixes.Size()> advanced{};
        Vector<usize> focus;  // child indices, the last first
    };
    Place KeptPlace() const;
    void GoBackTo(const Place& place);
    ui::Point scroll_to_{0.0f, 0.0f};
    bool scroll_pending_ = false;
    f32 width_ = 0.0f;
    f32 height_ = 0.0f;
};

}  // namespace game
