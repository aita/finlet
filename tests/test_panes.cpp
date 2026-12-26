#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/form.hpp"
#include "finlet/panes.hpp"
#include "finlet/theme.hpp"
#include "font.hpp"

using namespace controls;

namespace {

/* A Ui with a window of 400 by 300, the usual theme and the font of font.hpp. */
struct Program {
    Ui ui;
    Root *root = nullptr;
    double now = 0.0;
    std::vector<std::uint8_t> font = test_font::latin();

    Program() {
        ui.set_window(0, vec2(400, 300), 1);
        ui.tree().set_default_theme(default_theme(ui.tree().styles()));
        ui.fonts().set_default_font(ui.fonts().add(font));
        root = &make<Root>(ui);
        root->show();
    }
    void frame(double by = 0.016) { ui.frame(now += by); }
    void send(EventType type, float x, float y, PointerButton button = PointerButton::left, float wheel = 0.0f) {
        Event e;
        e.type = type;
        e.pos = {x, y};
        e.time = now;
        if (type != EventType::pointer_move && type != EventType::wheel) e.button = button;
        e.delta = {0.0f, wheel};
        ui.handle(e);
    }
    void down(float x, float y, PointerButton b = PointerButton::left) {
        send(EventType::pointer_move, x, y);
        send(EventType::pointer_down, x, y, b);
    }
    void up(float x, float y, PointerButton b = PointerButton::left) { send(EventType::pointer_up, x, y, b); }
    void click(float x, float y, PointerButton b = PointerButton::left) {
        down(x, y, b);
        up(x, y, b);
    }
    void drag(float x, float y, float to_x, float to_y, PointerButton b = PointerButton::left) {
        down(x, y, b);
        send(EventType::pointer_move, to_x, to_y);
        up(to_x, to_y, b);
    }
    void key(Key k, std::uint16_t mods = mod_none) {
        Event e;
        e.key = k;
        e.mods = mods;
        e.time = now;
        e.type = EventType::key_down;
        ui.handle(e);
        e.type = EventType::key_up;
        ui.handle(e);
    }
    bool there(ControlId id) { return ui.tree().get(id) != nullptr; }
};

basic::Rect rect_of(const Widget &w) { return as<basic::Rect>(w->rect()); }
basic::Rect window_of(const Widget &w) { return as<basic::Rect>(w->window_rect()); }
bool is_rect(const Widget &w, float x, float y, float width, float height) {
    const basic::Rect r = rect_of(w);
    if (r.x == x && r.y == y && r.w == width && r.h == height) return true;
    std::printf("  rect %g %g %g %g\n", r.x, r.y, r.w, r.h);
    return false;
}

}  // namespace

TEST(panes_split_lines_move) {
    Program p;
    auto &split = p.root->add<Split>();
    split->set_anchor(Anchor::full());
    auto &a = make<Panel>(p.ui);
    auto &b = make<Panel>(p.ui);
    CHECK(split.add_pane(a) && split.add_pane(b));
    int changes = 0;
    split.on_change = [&] { ++changes; };
    p.frame();
    CHECK(rect_of(a).w == 196.5f || rect_of(a).w == 197.0f || rect_of(a).w == 196.0f);
    const float left = rect_of(a).w;
    CHECK_NEAR(rect_of(b).x, left + 7.0f, 1.0);
    p.drag(left + 2.0f, 100.0f, left - 98.0f, 100.0f);
    p.frame();
    CHECK_NEAR(rect_of(a).w, left - 100.0f, 1.0);
    CHECK(changes > 0 && split.weights().size() == 2 && split.weights()[0] < split.weights()[1]);
    split.drag(0, -1000.0f);
    p.frame();
    CHECK_NEAR(rect_of(a).w, 24.0f, 1.0);
    // What it needs: a line between the panes, not one for each.
    a->set_min_size(vec2(10, 10));
    b->set_min_size(vec2(10, 10));
    CHECK_EQ(static_cast<int>(as<basic::Vec2>(split->min_size()).x), 27);
    // A pane of weight 0 keeps its size.
    auto &c = make<Panel>(p.ui);
    split.add_pane(c, 0.0, 60.0);
    p.frame();
    CHECK_EQ(static_cast<int>(rect_of(c).w), 60);
    a.destroy();
    p.frame();
    CHECK(split.panes().size() == 2 && split.children().size() == 3);
    split.on_change = [&] { split.destroy(); };
    const ControlId id = split.id();
    Widget &line = *split.children()[0];
    const basic::Rect r = window_of(line);
    p.drag(r.x + 2.0f, 100.0f, r.x + 30.0f, 100.0f);
    p.frame();
    CHECK(!p.there(id));
}

TEST(panes_tabs_show_one_page) {
    Program p;
    std::vector<int> heard;
    auto &tabs = p.root->add<Tabs>([&](int i) { heard.push_back(i); });
    tabs->set_anchor(Anchor::full());
    int closes = 0;
    auto &first = make<TabPage>(p.ui, "First", &make<Panel>(p.ui));
    auto &second = make<TabPage>(p.ui, "Second", nullptr, [&] { ++closes; });
    tabs.add_page(first);
    tabs.add_page(second);
    p.frame();
    CHECK(first->visible() && !second->visible());
    CHECK_EQ(static_cast<int>(rect_of(first).y), 34);
    const TabSpot s = tabs.tab_places()[1];
    p.click(s.x + 5.0f, 10.0f);
    CHECK((heard == std::vector<int>{1}) && second->visible() && tabs.page() == &second);
    p.click(s.x + s.width - 10.0f, 10.0f);
    CHECK_EQ(closes, 1);
    p.click(s.x + 5.0f, 10.0f, PointerButton::middle);
    CHECK_EQ(closes, 2);
    p.key(Key::left);
    CHECK_EQ(tabs.selected(), 0);
    p.key(Key::tab, mod_ctrl);
    CHECK_EQ(tabs.selected(), 1);
    p.key(Key::tab, mod_ctrl | mod_shift);
    CHECK_EQ(tabs.selected(), 0);
    // One put before the shown one leaves it shown.
    auto &zero = make<TabPage>(p.ui, "Zero");
    tabs.add_page(zero, 0);
    CHECK(tabs.selected() == 1 && tabs.page() == &first && tabs.pages()[0] == &zero);
    tabs.remove_page(first);
    CHECK(tabs.selected() == 1 && tabs.page() == &second);    // the next one takes its place
    p.frame();
    // The page's own cross takes it out, while it runs.
    const ControlId second_id = second.id(), tabs_id = tabs.id();
    second.on_close = [&] { tabs.remove_page(second); };
    TabSpot t = tabs.tab_places()[1];
    p.click(t.x + t.width - 10.0f, 10.0f);
    p.frame();
    CHECK(!p.there(second_id) && tabs.pages().size() == 1);
    zero.on_close = [&] { tabs.destroy(); };
    p.frame();
    t = tabs.tab_places()[0];
    p.click(t.x + t.width - 10.0f, 10.0f);
    p.frame();
    CHECK(!p.there(tabs_id));

    auto &more = p.root->add<Tabs>();
    more->set_anchor(Anchor::full());
    more.add_page(make<TabPage>(p.ui, "A"));
    more.add_page(make<TabPage>(p.ui, "B"));
    const ControlId more_id = more.id();
    more.on_change = [&](int) { more.destroy(); };
    p.frame();
    p.click(more.tab_places()[1].x + 5.0f, 10.0f);
    p.frame();
    CHECK(!p.there(more_id));
}

TEST(panes_collapsing_opens) {
    Program p;
    auto &column = p.root->add<VBox>();
    column->set_size(vec2(200, 200));
    std::vector<bool> heard;
    auto &fold = column.add<Collapsing>("More", false, [&](bool on) { heard.push_back(on); });
    auto &inside = fold.body().add<Panel>();
    inside->set_min_size(vec2(20, 20));
    auto &below = column.add<Panel>();
    p.frame();
    const float y = rect_of(below).y;
    CHECK(!inside->shown());
    const basic::Rect head = window_of(fold.header());
    p.click(head.x + 5.0f, head.y + 5.0f);
    p.frame();
    CHECK(fold.is_open() && inside->shown() && rect_of(below).y > y && heard == std::vector<bool>{true});
    p.key(Key::left);
    CHECK(!fold.is_open() && (heard == std::vector<bool>{true, false}));
    p.key(Key::enter);
    CHECK(fold.is_open());
    fold.clear();    // (its own line and body too)
    fold.set_open(false);
    fold.set_text("gone");
    p.frame();
    auto &window = p.root->add<InnerWindow>("W");
    window.clear();
    p.frame();
    window.fold(true);
    p.frame();
    const ControlId id = window.id();
    CHECK(p.there(id));
    window.destroy();
    auto &second = column.add<Collapsing>("Other", true);
    const ControlId other = second.id();
    second.on_change = [&](bool) { second.destroy(); };
    p.frame();
    const basic::Rect line = window_of(second.header());
    p.click(line.x + 5.0f, line.y + 5.0f);
    p.frame();
    CHECK(!p.there(other));
}

TEST(panes_inner_windows_move_resize_and_fold) {
    Program p;
    int closed = 0;
    auto &a = p.root->add<InnerWindow>("A", InnerWindowOptions{.x = 10, .y = 10});
    a.on_close = [&] { ++closed; };
    auto &b = p.root->add<InnerWindow>("B", InnerWindowOptions{.x = 60, .y = 20, .width = 150, .height = 100});
    p.frame();
    CHECK(b->z() > a->z() && is_rect(b, 60, 20, 150, 100));
    const float top = b.bar_height();
    p.drag(150, 20 + top * 0.5f, 180, 60 + top * 0.5f);
    p.frame();
    CHECK(rect_of(b).x == 90 && rect_of(b).y == 60);
    basic::Rect r = window_of(b);
    p.drag(r.x + r.w - 5, r.y + r.h - 5, r.x + r.w + 15, r.y + r.h + 5);
    p.frame();
    CHECK(rect_of(b).w == 170 && rect_of(b).h == 110);
    p.click(rect_of(b).x + rect_of(b).w - 20.0f, r.y + top * 0.5f);
    p.frame();
    CHECK(b.folded() && rect_of(b).h == top && rect_of(b).w == 170);
    b.fold(false);
    p.frame();
    CHECK_EQ(static_cast<int>(rect_of(b).h), 110);
    p.drag(92, 120, 82, 120);    // its left side; the right one stays
    p.frame();
    CHECK(rect_of(b).x == 80 && rect_of(b).w == 180 && rect_of(b).h == 110);
    p.click(rect_of(a).x + rect_of(a).w - 12.0f, rect_of(a).y + 10.0f);
    CHECK(closed == 1 && a->z() > b->z());
    // A drag that ends a second click only moves it.
    p.frame(1.0);
    const float x = rect_of(a).x + 20.0f, y = rect_of(a).y + 10.0f;
    p.click(x, y);
    p.down(x, y);
    p.send(EventType::pointer_move, x + 3, y + 30);
    p.up(x, y);
    CHECK(!a.folded());
    // ... and a double click folds it.
    p.frame(1.0);
    p.click(rect_of(a).x + 20.0f, rect_of(a).y + 10.0f);
    p.click(rect_of(a).x + 20.0f, rect_of(a).y + 10.0f);
    CHECK(a.folded());
    // However often they are raised, the last one is in front.
    bool in_order = true;
    for (int i = 0; i < 900; ++i) {
        b.bring_to_front();
        in_order = in_order && b->z() > a->z();
        a.bring_to_front();
        in_order = in_order && a->z() > b->z();
    }
    CHECK(in_order && a->z() <= 801);
    const ControlId id = a.id();
    a.on_close = [&] { a.destroy(); };
    p.frame();
    p.click(rect_of(a).x + rect_of(a).w - 12.0f, rect_of(a).y + 10.0f);
    p.frame();
    CHECK(!p.there(id));
}

TEST(panes_inner_windows_stay_inside) {
    Program p;
    auto &floor = p.root->add<Panel>();
    floor->set_position(vec2(50, 40));
    floor->set_size(vec2(300, 200));
    auto &w = floor.add<InnerWindow>("W", InnerWindowOptions{.x = 250, .y = 20, .width = 120, .height = 80});
    p.frame();
    p.frame();
    CHECK(is_rect(w, 180, 20, 120, 80));
    const float places[][4] = {{900, 900, 180, 120}, {-900, -900, 0, 0}, {390, 50, 180, 0}};
    for (const auto &to : places) {
        const basic::Rect r = window_of(w);
        p.drag(r.x + 20, r.y + 10, to[0], to[1]);
        p.frame();
        CHECK(is_rect(w, to[2], to[3], 120, 80));
    }
    w->set_position(vec2(100, 60));
    p.frame();
    w.pull(1, 1, 500, 500);
    p.frame();
    CHECK(is_rect(w, 100, 60, 200, 140));
    w.pull(-1, -1, -500, -500);
    p.frame();
    CHECK(is_rect(w, 0, 0, 300, 200));
    w->set_size(vec2(120, 80));
    w->set_position(vec2(180, 120));
    p.frame();
    floor->set_size(vec2(200, 150));
    p.frame();
    p.frame();
    CHECK(is_rect(w, 80, 70, 120, 80));
    floor->set_size(vec2(90, 50));
    p.frame();
    p.frame();
    CHECK(is_rect(w, 0, 0, 120, 80));
    floor->set_size(vec2(300, 200));
    w.fold(true);
    w->set_position(vec2(0, 200 - w.bar_height()));
    p.frame();
    CHECK_EQ(static_cast<int>(rect_of(w).y), static_cast<int>(200 - w.bar_height()));
    w.fold(false);
    p.frame();
    p.frame();
    CHECK(is_rect(w, 0, 120, 120, 80));
    // In a row it has no place of its own.
    auto &row = p.root->add<HBox>();
    row->set_min_size(vec2(50, 0));
    row.add<InnerWindow>("R", InnerWindowOptions{.width = 90});
    p.frame();
    p.frame();
}

TEST(panes_folding_before_a_layout_keeps_the_width) {
    Program p;
    auto &w = p.root->add<InnerWindow>("W", InnerWindowOptions{.width = 90, .height = 70});
    w.fold(true);
    p.frame();
    CHECK_EQ(static_cast<int>(rect_of(w).w), 90);
    w.fold(false);
    p.frame();
    CHECK_EQ(static_cast<int>(rect_of(w).h), 70);
}

TEST(panes_zoom_view) {
    Program p;
    int pressed = 0;
    auto &box = make<VBox>(p.ui);
    box->set_align(Align::start);
    auto &b = box.add<Button>("b", [&] { ++pressed; });
    b->set_min_size(vec2(40, 30));
    auto &v = p.root->add<ZoomView>(&box);
    v->set_anchor(Anchor::full());
    p.frame();
    v.zoom_at(2.0, 0.0, 0.0);
    v.move_view(100.0, 50.0);
    p.frame();
    const basic::Rect r = window_of(b);
    CHECK(r.x == 100 && r.y == 50 && r.w == 80 && r.h == 60);
    p.click(170, 100);
    CHECK_EQ(pressed, 1);
    p.drag(300, 200, 310, 220);
    CHECK(v.view_x() == 110 && v.view_y() == 70);
    // A drag from a widget inside does not move the view; the middle button's does.
    p.frame();
    p.drag(130, 90, 160, 130);
    CHECK(v.view_x() == 110 && v.view_y() == 70);
    p.drag(130, 90, 140, 100, PointerButton::middle);
    CHECK(v.view_x() == 120 && v.view_y() == 80);
    p.frame();
    p.send(EventType::pointer_move, 120, 80);
    p.send(EventType::wheel, 120, 80, PointerButton::none, 1.0f);
    CHECK(v.zoom() > 2.0);
    CHECK_NEAR(v.view_x(), 120.0, 0.01);
}

TEST(panes_in_a_file) {
    register_widget<Split>();
    register_widget<TabPage>();
    register_widget<Tabs>();
    register_widget<Collapsing>();
    register_widget<InnerWindow>();
    register_widget<ZoomView>();
    Program p;
    auto &column = p.root->add<VBox>();
    auto &tabs = column.add<Tabs>();
    tabs.add_page(make<TabPage>(p.ui, "First"));
    tabs.add_page(make<TabPage>(p.ui, "Second"));
    tabs.page();
    tabs.set_selected(1);
    tabs.pages()[0]->add<Label>("1");
    auto &split = column.add<Split>(Direction::column);
    split.add_pane(make<Label>(p.ui, "a"), 2.0);
    split.add_pane(make<Label>(p.ui, "b"), 0.0, 60.0);
    auto &floor = column.add<Panel>();
    floor->set_min_size(vec2(0, 150));
    auto &tool = floor.add<InnerWindow>("Tool", InnerWindowOptions{.x = 8, .y = 6, .resizable = false, .collapsible = false});
    tool.body().add<Label>("in");
    auto &folded = floor.add<InnerWindow>("Folded", InnerWindowOptions{.x = 4, .y = 90, .width = 90, .height = 70});
    folded.fold(true);
    auto &zoom = column.add<ZoomView>(&make<Label>(p.ui, "big"), 2.0);
    zoom.move_view(5, 6);
    column.add<Collapsing>("More", true).body().add<Label>("inside");

    std::string error;
    const std::string first = save_form(column, false, &error);
    CHECK(error.empty());
    Form form = load_form(p.ui, first);
    if (!form) std::printf("  %s\n", form.error.c_str());
    CHECK(static_cast<bool>(form));
    if (!form) return;
    const std::string second = save_form(*form.root);
    // (Loading gives what fills an InnerWindow its `grow`.)
    Form again = load_form(p.ui, second);
    CHECK(static_cast<bool>(again));
    if (!again) return;
    CHECK(save_form(*again.root) == second);
    const Vector<Widget *> parts = again.root->children();
    CHECK(parts.size() == 5 && parts[0]->as<Tabs>() && parts[0]->as<Tabs>()->selected() == 1);
    CHECK(parts[1]->as<Split>() && parts[1]->as<Split>()->weights()[1] == 0.0);
    InnerWindow *w = parts[2]->children()[0]->as<InnerWindow>();
    CHECK(w && !w->resizable() && !w->collapsible());
    InnerWindow *f = parts[2]->children()[1]->as<InnerWindow>();
    CHECK(f && f->folded());
    if (f) CHECK(is(f->control().size(), 90, 0));    // (only its title)
    if (f) {
        f->fold(false);
        CHECK_EQ(static_cast<int>(as<basic::Vec2>((*f)->size()).x), 90);
        CHECK_EQ(static_cast<int>(as<basic::Vec2>((*f)->size()).y), 70);
    }

    const auto wrong = [&](const char *root, const char *want) {
        const std::string text = std::string(R"({"format": "finlet.ui", "version": 1, "root": )") + root + "}";
        const Form made = load_form(p.ui, text);
        CHECK(!made && made.error == want);
        if (made.error != want) std::printf("  %s\n", made.error.c_str());
    };
    wrong(R"({"type": "Tabs", "children": [{"type": "Label"}]})", "root.children: TabPages are wanted");
    wrong(R"({"type": "Tabs", "selected": 2, "children": [{"type": "TabPage"}]})", "root.selected: there is no such page");
    // More than one thing in a ZoomView is in a column.
    const Form many = load_form(p.ui, R"({"format": "finlet.ui", "version": 1,
        "root": {"type": "ZoomView", "children": [{"type": "Label"}, {"type": "Label"}]}})");
    CHECK(static_cast<bool>(many));
    if (many) CHECK(many.root->as<ZoomView>()->content()->as<VBox>());
}
