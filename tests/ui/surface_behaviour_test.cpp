// What a surface does at the edges of a batch of input: popups that have just closed, dialogs opened from menus, a
// release with no press, ids after removals, and a list whose items change.
#include <catch2/catch_test_macros.hpp>

#include "build_paths.h"
#include "font_support.h"
#include "ui/layout.h"
#include "ui/surface.h"
#include "ui/testing/harness.h"
#include "ui/theme.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/list_box.h"
#include "ui/widgets/text_field.h"

using namespace vse;
using namespace vse::ui;

namespace
{

Rect SbRect(f32 x, f32 y, f32 w, f32 h)
{
    Rect r;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    return r;
}

// Counts the presses and releases it is given; a release can close a popup or open a dialog.
class SbPane : public Widget
{
public:
    SbPane() : Widget(StringView("pane")) { SetFocusable(true); }
    Size Measure(const Constraints&) override { return Size{80, 60}; }
    void OnEvent(Event& e) override
    {
        downs += e.type == EventType::PointerDown ? 1 : 0;
        ups += e.type == EventType::PointerUp ? 1 : 0;
        if (e.type == EventType::PointerUp && action != nullptr)
        {
            action(*this);
        }
    }
    void (*action)(SbPane&) = nullptr;
    int downs = 0;
    int ups = 0;
};

struct SbRig
{
    SbRig() : h(400, 300, 1, StringView(vse::build_paths::LIBERATION_SANS_FONT_FILE))
    {
        UniquePtr<TextField> f = MakeUnique<TextField>(StringView("field"));
        field = f.Get();
        field->SetBounds(SbRect(10, 250, 100, 30));
        h.GetSurface().Root()->AddChild(UniquePtr<Widget>(f.Release()));
        h.Advance(0);
    }
    Harness h;
    TextField* field = nullptr;
};

}  // namespace

TEST_CASE("Surface: a popup closed by one press of a batch is not there for the next", "[ui][popup]")
{
    SbRig rig;
    UniquePtr<SbPane> p = MakeUnique<SbPane>();
    SbPane* pane = p.Get();
    static int presses;  // the pane is gone by the time the batch is over
    presses = 0;
    pane->action = [](SbPane& self)
    {
        ++presses;
        self.GetSurface()->ClosePopup(&self);
    };
    rig.h.GetSurface().OpenPopup(UniquePtr<Widget>(p.Release()), SbRect(100, 40, 10, 10), PopupOptions());
    rig.h.Advance(0);
    // Two clicks that arrive within one frame.
    Event e;
    e.position = Point{120, 70};
    e.button = 1;
    for (const EventType type :
         {EventType::PointerDown, EventType::PointerUp, EventType::PointerDown, EventType::PointerUp})
    {
        e.type = type;
        rig.h.GetSurface().Post(e);
    }
    rig.h.Advance(0);
    CHECK(presses == 1);
}

TEST_CASE("Surface: a dialog opened from a popup gives the focus back to what had it before", "[ui][dialog]")
{
    for (const bool close_first : {false, true})
    {
        CAPTURE(close_first);
        SbRig rig;
        rig.field->RequestFocus();
        rig.h.Advance(0);
        UniquePtr<SbPane> p = MakeUnique<SbPane>();
        SbPane* pane = p.Get();
        static SbPane* dialog;
        static bool close;
        close = close_first;
        pane->action = [](SbPane& self)
        {
            Surface* surface = self.GetSurface();
            if (close)
            {
                surface->ClosePopup(&self);
            }
            UniquePtr<SbPane> d = MakeUnique<SbPane>();
            dialog = d.Get();
            surface->ShowModal(UniquePtr<Widget>(d.Release()));
        };
        rig.h.GetSurface().OpenPopup(UniquePtr<Widget>(p.Release()), SbRect(100, 40, 10, 10), PopupOptions());
        rig.h.Advance(0);
        rig.h.Click(120, 70);
        rig.h.Advance(0);
        CHECK(rig.h.GetSurface().Focus() == dialog);
        rig.h.GetSurface().CloseModal(dialog);
        rig.h.Advance(0);
        CHECK(rig.h.GetSurface().Focus() == rig.field);
    }
}

TEST_CASE("Surface: a release whose press was taken away reaches no widget", "[ui][input]")
{
    SbRig rig;
    UniquePtr<SbPane> p = MakeUnique<SbPane>();
    SbPane* pane = p.Get();
    pane->SetBounds(SbRect(10, 10, 80, 60));
    rig.h.GetSurface().Root()->AddChild(UniquePtr<Widget>(p.Release()));
    rig.h.Advance(0);
    rig.h.PointerDown(30, 30);
    rig.h.Advance(0);
    Event e;
    e.type = EventType::WindowFocusLost;
    rig.h.GetSurface().Post(e);
    e.type = EventType::WindowFocusGained;
    rig.h.GetSurface().Post(e);
    rig.h.PointerUp(30, 30);
    rig.h.Advance(0);
    CHECK(pane->downs == 1);
    CHECK(pane->ups == 0);
}

TEST_CASE("Widget: an unnamed child never gets the id another one has", "[ui][widgets]")
{
    Widget parent(StringView("parent"));
    Widget* first = parent.AddChild(MakeUnique<Widget>(StringView()));
    parent.AddChild(MakeUnique<Widget>(StringView()));
    Widget* third = parent.AddChild(MakeUnique<Widget>(StringView()));
    parent.RemoveChild(first);
    Widget* added = parent.AddChild(MakeUnique<Widget>(StringView()));
    CHECK(added->Id() != third->Id());
}

namespace
{

class SbModel : public ListModel
{
public:
    usize ItemCount() const override { return count; }
    StringView ItemText(usize) override { return StringView("item"); }
    usize count = 3;
};

}  // namespace

TEST_CASE("ListBox: a selection dropped because the items changed is reported", "[ui][widgets]")
{
    SbRig rig;
    SbModel model;
    UniquePtr<ListBox> l = MakeUnique<ListBox>(StringView("list"));
    ListBox* list = l.Get();
    list->SetBounds(SbRect(150, 20, 100, 100));
    list->SetModel(&model);
    rig.h.GetSurface().Root()->AddChild(UniquePtr<Widget>(l.Release()));
    rig.h.Advance(0);
    static int changes;
    changes = 0;
    list->Select(1);
    list->OnSelectionChanged().Connect([](void*, ListBox*) { ++changes; }, static_cast<void*>(nullptr));
    model.count = 5;
    list->ModelChanged();
    CHECK(list->SelectedCount() == 0);
    CHECK(changes == 1);
    list->ModelChanged();  // nothing selected: nothing to report
    CHECK(changes == 1);
}

TEST_CASE("TextField: moving text by dragging it inside the field is one undo step", "[ui][text]")
{
    SbRig rig;
    rig.field->SetText(StringView("abc def"));
    rig.field->RequestFocus();
    rig.h.Advance(0);
    rig.field->SetSelection(0, 3);
    rig.h.Advance(0);
    const Rect caret = rig.field->CaretRect();
    const f32 y = caret.y + caret.h / 2;
    rig.h.PointerDown(20, y);
    rig.h.Advance(0);
    rig.h.PointerMove(60, y);
    rig.h.Advance(0);
    rig.h.PointerMove(105, y);
    rig.h.Advance(0);
    rig.h.PointerUp(105, y);
    rig.h.Advance(0);
    REQUIRE(rig.field->Text() == StringView(" defabc"));
    CHECK(rig.field->Undo());
    CHECK(rig.field->Text() == StringView("abc def"));
}

namespace
{

// Notes the spacing its theme gives it while it is being arranged.
class SbSpacingProbe : public Widget
{
public:
    SbSpacingProbe() : Widget(StringView("probe")) {}
    void Arrange(const Rect& rect) override
    {
        seen = GetSurface()->Themes().Metric(MetricId::Spacing, 1.0f);
        Widget::Arrange(rect);
    }
    f32 seen = 0;
};

}  // namespace

TEST_CASE("Layout: a widget is arranged with the theme overrides of its ancestors", "[ui][layout]")
{
    SbRig rig;
    ThemeBuilder builder;
    builder.SetMetric(MetricId::Spacing, 37);
    const Theme wide = builder.Build();
    UniquePtr<StackLayout> stack = MakeUnique<StackLayout>(StringView("stack"));
    stack->SetBounds(SbRect(10, 10, 100, 100));
    stack->SetThemeOverride(&wide);
    UniquePtr<SbSpacingProbe> p = MakeUnique<SbSpacingProbe>();
    SbSpacingProbe* probe = p.Get();
    stack->AddChild(UniquePtr<Widget>(p.Release()));
    rig.h.GetSurface().Root()->AddChild(UniquePtr<Widget>(stack.Release()));
    rig.h.Advance(0);
    CHECK(probe->seen == 37.0f);
}

TEST_CASE("ListBox: the report of a dropped selection may remove the list, even from inside layout", "[ui][widgets]")
{
    SbRig rig;
    SbModel model;
    UniquePtr<ListBox> l = MakeUnique<ListBox>(StringView("list"));
    ListBox* list = l.Get();
    list->SetBounds(SbRect(150, 20, 100, 100));
    list->SetModel(&model);
    rig.h.GetSurface().Root()->AddChild(UniquePtr<Widget>(l.Release()));
    rig.h.Advance(0);
    list->Select(1);
    list->OnSelectionChanged().Connect([](void*, ListBox* box) { box->RemoveFromParent(); },
                                       static_cast<void*>(nullptr));
    model.count = 5;
    list->SetProps(LayoutProps());  // the next layout finds the other item count
    rig.h.Advance(0);
    rig.h.Advance(0);
    CHECK(rig.h.Find(StringView("list")) == nullptr);
}

namespace
{

// A popup that takes another widget with it when it is destroyed.
class SbTaker : public SbPane
{
public:
    ~SbTaker() override
    {
        if (victim != nullptr)
        {
            victim->RemoveFromParent();
        }
    }
    Widget* victim = nullptr;
};

}  // namespace

TEST_CASE("Surface: the widget a dialog would give the focus back to may go while its popups close", "[ui][dialog]")
{
    SbRig rig;
    rig.field->RequestFocus();
    rig.h.Advance(0);
    UniquePtr<SbTaker> p = MakeUnique<SbTaker>();
    p->victim = rig.field;
    rig.h.GetSurface().OpenPopup(UniquePtr<Widget>(p.Release()), SbRect(100, 40, 10, 10), PopupOptions());
    rig.h.Advance(0);
    UniquePtr<SbPane> d = MakeUnique<SbPane>();
    SbPane* dialog = d.Get();
    rig.h.GetSurface().ShowModal(UniquePtr<Widget>(d.Release()));
    rig.h.Advance(0);
    rig.h.GetSurface().CloseModal(dialog);
    rig.h.Advance(0);
    CHECK(rig.h.GetSurface().Focus() == nullptr);
}

TEST_CASE("TextField: a drag whose text was replaced is dropped as new text", "[ui][text]")
{
    SbRig rig;
    rig.field->SetText(StringView("abc def"));
    rig.field->RequestFocus();
    rig.h.Advance(0);
    rig.field->SetSelection(4, 7);
    rig.h.Advance(0);
    const Rect caret = rig.field->CaretRect();
    const f32 y = caret.y + caret.h / 2;
    rig.h.PointerDown(caret.x - 8, y);
    rig.h.PointerMove(60, y);
    rig.field->SetText(StringView("x"));
    rig.h.PointerMove(12, y);
    rig.h.PointerUp(12, y);
    CHECK(rig.field->Text() == StringView("defx"));
}

TEST_CASE("TextField: dropping its own text back after the program cleared the field keeps the text", "[ui][text]")
{
    SbRig rig;
    rig.field->SetText(StringView("abc"));
    rig.field->RequestFocus();
    rig.h.Advance(0);
    rig.field->SetSelection(0, 3);
    rig.h.Advance(0);
    const Rect caret = rig.field->CaretRect();
    const f32 y = caret.y + caret.h / 2;
    rig.h.PointerDown(20, y);
    rig.h.PointerMove(60, y);
    rig.field->SetText(StringView(""));
    rig.h.PointerMove(30, y);
    rig.h.PointerUp(30, y);
    CHECK(rig.field->Text() == StringView("abc"));
}
