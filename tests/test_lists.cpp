#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/form.hpp"
#include "finlet/lists.hpp"
#include "finlet/theme.hpp"
#include "font.hpp"

using namespace controls;

namespace {

/* A Ui with a window of 200 by 100, the usual theme and the font of font.hpp. */
struct Program {
    Ui ui;
    Root *root = nullptr;
    double now = 0.0;
    std::vector<std::uint8_t> font = test_font::latin();

    explicit Program(float height = 100) {
        ui.set_window(0, vec2(200, height), 1);
        ui.tree().set_default_theme(default_theme(ui.tree().styles()));
        ui.fonts().set_default_font(ui.fonts().add(font));
        root = &make<Root>(ui);
        root->show();
    }
    void frame(double by = 0.016) { ui.frame(now += by); }
    void send(EventType type, float x, float y, PointerButton button = PointerButton::left, bool finger = false) {
        Event e;
        e.type = type;
        e.pos = {x, y};
        e.time = now;
        if (finger) {
            e.pointer = 1;
            e.kind = PointerKind::touch;
        }
        if (type != EventType::pointer_move) e.button = button;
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

Vector<std::string> numbered(int n) {
    Vector<std::string> out;
    for (int i = 0; i < n; ++i) out.push_back("row " + std::to_string(i));
    return out;
}
float scrolled(const Widget &w) { return as<basic::Vec2>(w->scroll_offset()).y; }

}  // namespace

TEST(lists_choose_and_move_rows) {
    Program p;
    auto &v = p.root->add<ListView>(numbered(1000));
    v->set_anchor(Anchor::full());
    std::string heard;
    v.on_select = [&](int i) { heard += "s" + std::to_string(i) + " "; };
    v.on_activate = [&](int i) { heard += "a" + std::to_string(i) + " "; };
    p.frame();
    p.click(20, 30);
    CHECK(v.selected() == 1 && heard == "s1 " && v->states() & state::focus);
    p.key(Key::down);
    p.key(Key::enter);
    CHECK(heard == "s1 s2 a2 ");
    p.key(Key::end);
    p.frame();
    CHECK(v.selected() == 999 && scrolled(v) > 23000.0f);
    v.multiple = true;
    p.key(Key::up, mod_shift);
    CHECK((v.selection() == Vector<int>{998, 999}));
    p.key(Key::home);
    heard.clear();
    p.key(Key::a, mod_ctrl | mod_primary);
    CHECK(v.selection().size() == 1000 && heard == "s0 ");
    v.set_selected(0);
    Vector<int> moved;
    v.on_move = [&](int a, int b) { moved = {a, b}; };
    p.frame();
    p.down(20, 5);
    p.send(EventType::pointer_move, 20, 64);
    p.frame();
    p.up(20, 64);
    CHECK((moved == Vector<int>{0, 2}));
    // A double click activates.
    heard.clear();
    p.frame(1.0);
    p.click(20, 30);
    p.click(20, 30);
    CHECK(heard == "s1 a1 ");
    // Ctrl keeps the others; the right button leaves a chosen row alone.
    p.frame(1.0);
    Event e;
    e.type = EventType::pointer_down;
    e.pos = {20, 55};
    e.button = PointerButton::left;
    e.mods = mod_ctrl | mod_primary;
    e.time = p.now;
    p.ui.handle(e);
    p.up(20, 55);
    CHECK((v.selection() == Vector<int>{1, 2}));
    p.click(20, 30, PointerButton::right);
    CHECK((v.selection() == Vector<int>{1, 2}));
    v.items.resize(2);
    v.refresh();
    CHECK(v.selection() == Vector<int>{1});
    CHECK_EQ(v.current(), 1);
    v.clear();    // (its rows too)
    v.refresh();
    v.choose(0);
    p.frame();
}

TEST(lists_a_finger_scrolls_them) {
    Program p;
    auto &v = p.root->add<ListView>(numbered(100));
    v->set_anchor(Anchor::full());
    p.frame();
    p.send(EventType::pointer_down, 20, 80, PointerButton::left, true);
    p.send(EventType::pointer_move, 20, 60, PointerButton::left, true);
    p.send(EventType::pointer_move, 20, 20, PointerButton::left, true);
    p.send(EventType::pointer_up, 20, 20, PointerButton::left, true);
    CHECK(scrolled(v) > 0.0f);
}

TEST(lists_may_end_in_their_own_calls) {
    Program p;
    const auto list = [&]() -> ListView & {
        auto &v = p.root->add<ListView>(numbered(5));
        v->set_anchor(Anchor::full());
        p.frame(1.0);
        return v;
    };
    {
        ListView &v = list();
        const ControlId id = v.id();
        v.on_select = [&](int) { v.destroy(); };
        p.click(20, 30);
        p.frame();
        CHECK(!p.there(id));
    }
    {
        ListView &v = list();
        const ControlId id = v.id();
        v.on_activate = [&](int) { v.destroy(); };
        p.click(20, 30);
        p.click(20, 30);
        p.frame();
        CHECK(!p.there(id));
    }
    {
        ListView &v = list();
        const ControlId id = v.id();
        v.on_pick = [&](int) { v.destroy(); };
        p.click(20, 30);
        p.frame();
        CHECK(!p.there(id));
    }
    {
        ListView &v = list();
        const ControlId id = v.id();
        v.on_move = [&](int, int) { v.destroy(); };
        p.down(20, 10);
        p.send(EventType::pointer_move, 20, 70);
        p.up(20, 70);
        p.frame();
        CHECK(!p.there(id));
    }
}

TEST(lists_trees_open_and_close) {
    Program p(200);
    const TreeNodeRef leaf = tree_node("leaf");
    const TreeNodeRef top = tree_node("top", {tree_node("a"), leaf});
    auto &v = p.root->add<TreeView>(Vector<TreeNodeRef>{top, tree_node("other")});
    v->set_anchor(Anchor::full());
    int activated = 0;
    v.on_activate = [&](int) { ++activated; };
    p.frame();
    CHECK_EQ(v.count(), 2);
    p.click(10, 10);
    CHECK(top->open && v.count() == 4);
    p.frame();
    p.click(50, 58);
    CHECK(v.selected_node() == leaf);
    p.key(Key::left);
    CHECK(v.selected_node() == top);
    p.key(Key::left);
    CHECK(!top->open && v.count() == 2);
    p.key(Key::right);
    p.key(Key::right);
    CHECK(top->open && v.selected() == 1);
    // Two clicks on the arrow open and close: they activate nothing.
    p.frame(1.0);
    p.click(10, 10);
    p.click(10, 10);
    CHECK(top->open && activated == 0);
    p.frame(1.0);
    p.click(60, 10);
    p.click(60, 10);
    CHECK(!top->open && activated == 1);
    const ControlId id = v.id();
    v.on_activate = [&](int) { v.destroy(); };
    p.key(Key::enter);
    p.frame();
    CHECK(!p.there(id));
}

TEST(lists_in_a_file) {
    register_widget<ListView>();
    register_widget<TreeView>();
    Program p;
    auto &column = p.root->add<VBox>();
    auto &list = column.add<ListView>(Vector<std::string>{"a", "b", "c"}, 20.0f);
    list.multiple = true;
    list.set_selected(2);
    column.add<TreeView>(Vector<TreeNodeRef>{tree_node("Scene", {tree_node("Camera"), tree_node("Light")}, true)});
    column.add<ListView>();
    column.add<TreeView>();
    std::string error;
    const std::string first = save_form(column, false, &error);
    CHECK(error.empty());
    Form form = load_form(p.ui, first);
    if (!form) std::printf("  %s\n", form.error.c_str());
    CHECK(static_cast<bool>(form));
    if (!form) return;
    CHECK(save_form(*form.root) == first);
    const Vector<Widget *> parts = form.root->children();
    ListView *l = parts[0]->as<ListView>();
    TreeView *t = parts[1]->as<TreeView>();
    CHECK(l && l->selected() == 2 && l->multiple && l->items.size() == 3);
    CHECK(t && t->count() == 3 && t->shown_nodes()[2]->text == "Light");
}

TEST(lists_rows_of_different_heights) {
    Program p;
    Vector<std::string> texts = numbered(100);
    texts[1] = "one two three four five six seven eight nine ten eleven twelve";
    texts[3] = "a\nb\nc";
    auto &v = p.root->add<ListView>(texts);
    v->set_anchor(Anchor::full());
    v.wrap = true;
    p.frame();
    const auto high = [&](int i) { return v.row_bottom(i) - v.row_top(i); };
    CHECK(high(0) == 24.0f && high(2) == 24.0f && high(1) > 40.0f && high(3) > 40.0f);
    CHECK_NEAR(as<basic::Rect>(v.rows()->rect()).h, v.row_bottom(99), 0.01);
    for (int i : {0, 1, 2, 3, 50, 99}) CHECK(v.row_at(v.row_top(i) + 1.0f) == i && v.row_at(v.row_bottom(i) - 1.0f) == i);
    CHECK(v.row_at(-1.0f) == -1 && v.row_at(v.row_bottom(99) + 1.0f) >= 100);
    // A click on the last line of the second row is on that row.
    const float inside = 5.0f;
    p.click(20, inside + v.row_bottom(1) - 4.0f);
    CHECK_EQ(v.selected(), 1);
    p.key(Key::end);
    p.frame();
    CHECK(v.selected() == 99);
    CHECK_NEAR(scrolled(v), as<basic::Vec2>(v->max_scroll()).y, 0.01);
    p.key(Key::page_up);
    CHECK(v.selected() < 99 && v.selected() >= 94);
    p.key(Key::page_down);
    CHECK_EQ(v.selected(), 99);
    p.key(Key::home);
    p.key(Key::down);
    p.key(Key::down);
    CHECK_EQ(v.selected(), 2);
    // Narrower: more lines.
    const float before = high(1);
    p.ui.set_window(0, vec2(120, 100), 1);
    p.frame();
    CHECK(high(1) > before);
}

namespace {
/* Asks for the heights of rows, and counts how often. */
struct Measured : Is<Measured, ListView> {
    static constexpr const char *type = "Measured";
    int rows_there = 10;
    mutable int asked = 0;
    explicit Measured(Ui &ui) : Is(ui) { wrap = true; }
    int count() const override { return rows_there; }
    float height_of(int i, float) const override {
        ++asked;
        return i == 2 ? 0.0f : 10.0f * static_cast<float>(1 + i % 3);
    }
    void draw_row(Painter &, int, Rect, StateMask) override {}
};
}  // namespace

TEST(lists_ask_for_a_height_once) {
    Program p;
    auto &v = p.root->add<Measured>();
    v->set_anchor(Anchor::full());
    v.follow = true;
    p.frame();
    const int first = v.asked;
    CHECK(first >= 10 && first <= 20);    // (with and without room for the bar)
    CHECK(v.row_top(3) == 30.0f && v.row_at(29.0f) == 1 && v.row_at(30.0f) == 3);
    p.key(Key::down);
    v->scroll_to(vec2(0, 5));
    p.root->control().mark_layout();
    p.frame();
    CHECK_EQ(v.asked, first);
    // Rows at the end: only those are asked for. It is not at the end, so it stays where it is.
    v.rows_there = 12;
    v.refresh(10);
    p.frame();
    CHECK(v.asked - first >= 2 && v.asked - first <= 4 && scrolled(v) == 5.0f);
    // At the end it follows.
    v->scroll_to(vec2(0, 1.0e6f));
    v.rows_there = 20;
    v.refresh(12);
    p.frame();
    CHECK(scrolled(v) > 100.0f);
    CHECK_EQ(scrolled(v), as<basic::Vec2>(v->max_scroll()).y);
}
