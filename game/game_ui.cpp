#include "game_ui.h"

#include "cstr/format.h"
#include "log/output.h"
#include "ui/layout.h"
#include "ui/settings_view.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/display.h"
#include "ui/widgets/label.h"
#include "ui/widgets/scroll.h"

namespace game
{

namespace
{

constexpr f32 kEdge = 16.0f;
constexpr f32 kAim = 40.0f;        // the side of the reticle
constexpr f32 kCrosshair = 64.0f;  // and of the crosshair, whose picture is mostly empty
constexpr f32 kButtonWidth = 240.0f;
constexpr f32 kSettingsWidth = 460.0f;

ui::Widget* Add(ui::Widget& parent, ui::Widget* child)
{
    return parent.AddChild(UniquePtr<ui::Widget>(child));
}

// A widget at a point of its parent, as large as it measures: `x` and `y` of 0, 0.5 or 1 say which of its sides or
// its middle is there.
void Anchor(ui::Widget& widget, f32 x, f32 y, f32 left, f32 top)
{
    ui::LayoutProps props = widget.Props();
    props.anchor = ui::AnchorSpec{x, y, x, y, left, top, 0.0f, 0.0f};
    widget.SetProps(props);
}

void MinSize(ui::Widget& widget, f32 width, f32 height)
{
    ui::LayoutProps props = widget.Props();
    props.min = ui::Size{width, height};
    widget.SetProps(props);
}

ui::Label* AddLabel(ui::Widget& parent, const char* name, StringView text)
{
    auto* label = MakeUnique<ui::Label>(StringView(name), text).Release();
    label->SetPassThrough(true);
    label->SetColor(0xFFFFFFFFu);
    Add(parent, label);
    return label;
}

ui::Image* AddImage(ui::Widget& parent, const char* name, ui::ImageId id, f32 side)
{
    auto* image = MakeUnique<ui::Image>(StringView(name)).Release();
    image->SetImage(id, ui::Size{side, side});
    image->SetPassThrough(true);
    MinSize(*image, side, side);
    Add(parent, image);
    return image;
}

}  // namespace

// A panel in the middle of the screen: Escape goes back, the arrows move between its controls.
class GameUi::MenuPanel : public ui::Panel
{
public:
    MenuPanel(GameUi& owner, const char* name) : ui::Panel(StringView(name)), owner_(owner)
    {
        SetPadding(ui::Insets{24.0f, 16.0f, 24.0f, 16.0f});
        auto* rows = MakeUnique<ui::BoxLayout>(ui::Orientation::Vertical, StringView("rows")).Release();
        rows->SetSpacing(8.0f);
        rows_ = rows;
        Add(*this, rows);
    }

    ui::Widget& Rows() { return *rows_; }

    void Title(StringView text)
    {
        ui::Label* title = AddLabel(*rows_, "title", text);
        title->SetThemeOverride(&owner_.title_theme_);
    }

    void Button(const char* name, const char* text) { AddButton(*rows_, name, text, kButtonWidth); }

    // Two beside each other, for a screen too low for one under the other.
    void Pair(const char* name, const char* text, const char* other_name, const char* other_text)
    {
        auto* row = MakeUnique<ui::BoxLayout>(ui::Orientation::Horizontal, StringView("pair")).Release();
        row->SetSpacing(8.0f);
        Add(*rows_, row);
        AddButton(*row, name, text, 0.5f * (kButtonWidth - 8.0f));
        AddButton(*row, other_name, other_text, 0.5f * (kButtonWidth - 8.0f));
    }

    void AddButton(ui::Widget& parent, const char* name, const char* text, f32 width)
    {
        auto* button = MakeUnique<ui::Button>(StringView(name), StringView(text)).Release();
        button->OnClick().Connect([](void* user, ui::Button* clicked) { GameUi::Clicked(user, clicked); }, &owner_);
        MinSize(*button, width, 34.0f);
        Add(parent, button);
    }

    void OnEvent(ui::Event& event) override
    {
        if (event.type != ui::EventType::KeyDown || GetSurface() == nullptr)
        {
            return;
        }
        if (event.key == ui::Key::Up || event.key == ui::Key::Down)
        {
            event.handled = GetSurface()->FocusNext(event.key == ui::Key::Up);
        }
        else if (event.key == ui::Key::Escape && !event.repeat)
        {
            event.handled = true;
            owner_.Back();
        }
    }

private:
    GameUi& owner_;
    ui::Widget* rows_ = nullptr;
};

GameUi::GameUi(ui::Surface& surface, ui::Widget& root, settings::Settings* settings, settings::ApplyFn apply,
               void* user)
    : surface_(surface), root_(root), settings_(settings), apply_(apply), apply_user_(user)
{
    surface_.SetTheme(&ui::DefaultDarkTheme());
    // A label's style carries its own font: the title's lays a larger one over it.
    ui::Style large;
    large.font = ui::FontRef{0, 34.0f};
    title_theme_ = ui::ThemeBuilder().SetStyle(ui::widget_kind::kLabel, 0, large).Build();
    auto* hud = MakeUnique<ui::AnchorLayout>(StringView("hud")).Release();
    ui::LayoutProps fill;
    fill.anchor = ui::AnchorSpec{0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f};  // all of the program's root
    hud->SetProps(fill);
    hud->SetPassThrough(true);
    hud_ = Add(root, hud);

    ui::Image* heart = AddImage(*hud_, "health icon", kImageHealth, 24.0f);
    Anchor(*heart, 0.0f, 0.0f, kEdge, kEdge);
    health_ = AddLabel(*hud_, "health", StringView());
    Anchor(*health_, 0.0f, 0.0f, kEdge + 32.0f, kEdge + 2.0f);
    weapon_ = AddLabel(*hud_, "weapon", StringView());
    Anchor(*weapon_, 0.0f, 0.0f, kEdge, kEdge + 32.0f);
    objective_ = AddLabel(*hud_, "objective", StringView());
    prompt_ = AddLabel(*hud_, "prompt", StringView());
    notice_ = AddLabel(*hud_, "notice", StringView());
    crosshair_ = AddImage(*hud_, "crosshair", kImageCrosshair, kCrosshair);
    Anchor(*crosshair_, 0.5f, 0.5f, -0.5f * kCrosshair, -0.5f * kCrosshair);
    reticle_ = AddImage(*hud_, "reticle", kImageReticle, kAim);
    reticle_->SetVisible(false);
    width_ = surface_.Width();
    height_ = surface_.Height();
}

GameUi::~GameUi()
{
    Close();
    hud_->RemoveFromParent();
}

void GameUi::SetHud(const HudState& hud)
{
    Array<char, 32> text;
    FormatTo(text.Data(), text.Size(), "%d", hud.health);
    health_->SetText(StringView(text.Data()));
    weapon_->SetText(hud.weapon);
    objective_->SetText(hud.objective);
    prompt_->SetText(hud.prompt);
    // In the middle of the screen's width, by what each says now.
    ui::Constraints limits;
    limits.max_w = surface_.Width();
    limits.max_h = surface_.Height();
    Anchor(*objective_, 0.5f, 0.0f, -0.5f * objective_->MeasureTotal(limits).w, kEdge + 64.0f);
    Anchor(*prompt_, 0.5f, 0.75f, -0.5f * prompt_->MeasureTotal(limits).w, 0.0f);
    const bool playing = screen_ == Screen::Playing;
    crosshair_->SetVisible(playing && hud.first_person);
    const bool aiming = playing && !hud.first_person && hud.pointer_inside;
    reticle_->SetVisible(aiming);
    // The reticle is the pointer while it shows. Set on the program's root: the HUD passes the pointer through.
    if (aiming)
    {
        root_.SetCursor(os::CursorShape::Hidden);
    }
    else
    {
        root_.ClearCursor();
    }
    Anchor(*reticle_, 0.0f, 0.0f, hud.pointer.x - 0.5f * kAim, hud.pointer.y - 0.5f * kAim);
}

void GameUi::SetNotice(StringView text)
{
    message_ = String<HeapAllocator>(HeapAllocator::Default(), text);
    notice_->SetText(text);
    ui::Constraints limits;
    limits.max_w = surface_.Width();
    limits.max_h = surface_.Height();
    Anchor(*notice_, 0.5f, 0.85f, -0.5f * notice_->MeasureTotal(limits).w, 0.0f);
    if (menu_notice_ != nullptr)
    {
        menu_notice_->SetText(text);
        menu_notice_->SetVisible(text.Length() != 0);
    }
}

void GameUi::Show(Screen screen)
{
    if (screen == screen_)
    {
        return;
    }
    if (screen == Screen::Settings)
    {
        back_ = screen_;
    }
    Close();
    screen_ = screen;
    Open();
}

void GameUi::Close()
{
    if (modal_ != nullptr)
    {
        ui::Widget* closing = modal_;
        modal_ = nullptr;
        menu_notice_ = nullptr;
        surface_.CloseModal(closing);
    }
}

void GameUi::Open()
{
    // Behind the title, the settings it opened and the ends, the HUD would only be in the way.
    hud_->SetVisible(screen_ == Screen::Playing || screen_ == Screen::Paused);
    if (screen_ == Screen::Playing)
    {
        return;
    }
    crosshair_->SetVisible(false);
    reticle_->SetVisible(false);
    root_.ClearCursor();  // a menu needs its pointer before the next HUD update
    auto panel = MakeUnique<MenuPanel>(*this, "menu");
    switch (screen_)
    {
    case Screen::Title:
        panel->Title(StringView("Blackout Station"));
        if (has_save_)
        {
            panel->Button("load", "Continue");
        }
        panel->Button("play", has_save_ ? "New game" : "Play");
        panel->Button("settings", "Settings");
        panel->Button("quit", "Quit");
        break;
    case Screen::Paused:
        panel->Title(StringView("Paused"));
        panel->Button("resume", "Resume");
        panel->Pair("save", "Save", "load", "Load");
        panel->Button("settings", "Settings");
        panel->Pair("restart", "Restart", "quit", "Quit");
        break;
    case Screen::Won:
        panel->Title(StringView("The reactor is running"));
        panel->Button("restart", "Play again");
        panel->Button("quit", "Quit");
        break;
    case Screen::Lost:
        panel->Title(StringView("You are down"));
        if (has_save_)
        {
            panel->Button("load", "Load last save");
        }
        panel->Button("restart", "Try again");
        panel->Button("quit", "Quit");
        break;
    case Screen::Settings:
    {
        panel->Title(StringView("Settings"));
        auto list = MakeUnique<ui::BoxLayout>(ui::Orientation::Vertical, StringView("settings list"));
        list->SetSpacing(12.0f);
        for (const char* prefix : kSettingsPrefixes)
        {
            auto view = MakeUnique<ui::SettingsView>(settings_, StringView(prefix), StringView(prefix));
            view->SetApply(apply_, apply_user_);
            list->AddChild(UniquePtr<ui::Widget>(view.Release()));
        }
        auto* scroll = MakeUnique<ui::ScrollView>(StringView("scroll")).Release();
        scroll->SetPolicy(ui::ScrollPolicy::Never, ui::ScrollPolicy::Auto);
        scroll->SetContent(UniquePtr<ui::Widget>(list.Release()));
        // As large as the screen leaves room for, around the panel's edges, the title and the button.
        const f32 wide = surface_.Width() - 64.0f;
        const f32 tall = surface_.Height() - 170.0f;
        MinSize(*scroll, wide < kSettingsWidth ? wide : kSettingsWidth, tall < 480.0f ? tall : 480.0f);
        Add(panel->Rows(), scroll);
        panel->Button("back", "Back");
        break;
    }
    case Screen::Playing: break;
    }
    if (screen_ != Screen::Settings)
    {
        menu_notice_ = AddLabel(panel->Rows(), "menu notice", message_.View());
        menu_notice_->SetWrap(true);
        menu_notice_->SetVisible(message_.View().Length() != 0);
    }
    modal_ = surface_.ShowModal(UniquePtr<ui::Widget>(panel.Release()));
}

void GameUi::Back()
{
    if (screen_ == Screen::Settings)
    {
        Save();
        Show(back_);
    }
    else if (screen_ == Screen::Paused)
    {
        Show(Screen::Playing);
    }
}

void GameUi::Save()
{
    if (!settings_->SaveIfChanged().Ok())
    {
        out::PrintError("game: the settings could not be saved\n");
    }
}

void GameUi::Clicked(void* user, ui::Widget* button)
{
    GameUi& self = *static_cast<GameUi*>(user);
    const StringView name = button->Name();
    if (name == StringView("play"))
    {
        self.command_ = UiCommand::Play;
        self.Show(Screen::Playing);
    }
    else if (name == StringView("resume"))
    {
        self.Show(Screen::Playing);
    }
    else if (name == StringView("settings"))
    {
        self.Show(Screen::Settings);
    }
    else if (name == StringView("back"))
    {
        self.Back();
    }
    else if (name == StringView("restart"))
    {
        self.command_ = UiCommand::Restart;
        self.Show(Screen::Playing);
    }
    else if (name == StringView("save"))
    {
        self.command_ = UiCommand::Save;
    }
    else if (name == StringView("load"))
    {
        self.command_ = UiCommand::Load;
    }
    else if (name == StringView("quit"))
    {
        self.command_ = UiCommand::Quit;
    }
}

UiCommand GameUi::TakeCommand()
{
    const UiCommand command = command_;
    command_ = UiCommand::None;
    return command;
}

// The settings screen's scroll position, focus and advanced boxes; nothing to keep on the other screens.
GameUi::Place GameUi::KeptPlace() const
{
    Place place;
    if (screen_ != Screen::Settings || modal_ == nullptr)
    {
        return place;
    }
    if (auto* scroll = static_cast<ui::ScrollView*>(modal_->FindByName(StringView("scroll"))))
    {
        place.scroll = scroll->Offset();
    }
    for (usize i = 0; i < kSettingsPrefixes.Size(); ++i)
    {
        const auto* view = static_cast<ui::SettingsView*>(modal_->FindByName(StringView(kSettingsPrefixes[i])));
        place.advanced[i] = view != nullptr && view->AdvancedBox() != nullptr && view->AdvancedBox()->Checked();
    }
    // The focused widget, as the index of each child on the way down to it: the rebuilt tree has the same shape.
    for (const ui::Widget* w = surface_.Focus(); w != nullptr && w != modal_; w = w->Parent())
    {
        const ui::Widget* parent = w->Parent();
        for (usize i = 0; parent != nullptr && i < parent->ChildCount(); ++i)
        {
            if (parent->ChildAt(i) == w)
            {
                place.focus.Push(i);
            }
        }
        if (parent == nullptr)
        {
            place.focus.Clear();  // the focus was not in this menu
        }
    }
    return place;
}

void GameUi::GoBackTo(const Place& place)
{
    if (screen_ != Screen::Settings || modal_ == nullptr)
    {
        return;
    }
    for (usize i = 0; i < kSettingsPrefixes.Size(); ++i)
    {
        if (auto* view = static_cast<ui::SettingsView*>(modal_->FindByName(StringView(kSettingsPrefixes[i]))))
        {
            view->SetAdvancedShown(place.advanced[i]);
        }
    }
    ui::Widget* focus = modal_;
    for (usize i = place.focus.Size(); i > 0 && focus != nullptr; --i)
    {
        focus = place.focus[i - 1] < focus->ChildCount() ? focus->ChildAt(place.focus[i - 1]) : nullptr;
    }
    if (focus != nullptr && focus != modal_)
    {
        surface_.SetFocus(focus);
    }
    scroll_to_ = place.scroll;  // once the new menu has been laid out
    scroll_pending_ = true;
}

void GameUi::Update()
{
    if (scroll_pending_ && modal_ != nullptr)
    {
        scroll_pending_ = false;
        if (auto* scroll = static_cast<ui::ScrollView*>(modal_->FindByName(StringView("scroll"))))
        {
            scroll->SetOffset(scroll_to_);
        }
    }
    // A modal is placed when it is shown: a resized surface has it shown again.
    if (surface_.Width() == width_ && surface_.Height() == height_)
    {
        return;
    }
    width_ = surface_.Width();
    height_ = surface_.Height();
    if (modal_ != nullptr)
    {
        const Place place = KeptPlace();
        Close();
        Open();
        GoBackTo(place);
    }
}

}  // namespace game
