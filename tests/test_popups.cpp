#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/choices.hpp"
#include "finlet/form.hpp"
#include "finlet/popups.hpp"
#include "finlet/theme.hpp"
#include "font.hpp"

using namespace controls;

namespace {

/* A platform that has popup windows, on a screen that is there from the main window. */
struct Screen : Platform {
    basic::Rect area{-100, -50, 600, 400};
    WindowId last = 0;
    Vector<WindowId> open;
    basic::Rect rect_of_last;

    PlatformCapabilities capabilities() const override { return {true, true, true}; }
    void request_clipboard_text(WindowId) override {}
    void set_clipboard_text(std::string_view) override {}
    void set_cursor(WindowId, Cursor) override {}
    void start_text_input(WindowId, TextInputKind, basic::Rect) override {}
    void stop_text_input(WindowId) override {}
    basic::Rect work_area(WindowId) override { return area; }
    WindowId create_window(const WindowDesc &desc) override {
        CHECK(desc.popup);
        rect_of_last = desc.rect;
        open.push_back(++last);
        return last;
    }
    void destroy_window(WindowId window) override { std::erase(open, window); }
    void set_window_rect(WindowId, basic::Rect) override {}
    void set_window_title(WindowId, std::string_view) override {}
    void focus_window(WindowId) override {}
    bool open_url(std::string_view) override { return false; }
    void wake() override {}
};

struct Program {
    std::vector<std::uint8_t> font = test_font::latin();
    Ui ui;
    Root *root = nullptr;
    double now = 0.0;

    explicit Program(Platform *platform = nullptr, float w = 400, float h = 300) : ui(platform) {
        ui.set_window(0, vec2(w, h), 1);
        ui.tree().set_default_theme(default_theme(ui.tree().styles()));
        ui.fonts().set_default_font(ui.fonts().add(font));
        root = &make<Root>(ui);
        root->show();
    }
    void frame(double by = 0.016) { ui.frame(now += by); }
    void send(EventType type, float x, float y, WindowId window = 0) {
        Event e;
        e.type = type;
        e.window = window;
        e.pos = {x, y};
        e.time = now;
        if (type == EventType::pointer_down || type == EventType::pointer_up) e.button = PointerButton::left;
        ui.handle(e);
    }
    void move(float x, float y) { send(EventType::pointer_move, x, y); }
    void click(float x, float y, WindowId window = 0) {
        send(EventType::pointer_move, x, y, window);
        send(EventType::pointer_down, x, y, window);
        send(EventType::pointer_up, x, y, window);
        frame();
    }
    static Vec2 middle(const Widget &w) {
        const auto r = as<basic::Rect>(w->window_rect());
        return vec2(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    }
    void move_to(const Widget &w) {
        const auto p = as<basic::Vec2>(middle(w));
        move(p.x, p.y);
    }
    void click_on(const Widget &w) {
        frame();
        const auto p = as<basic::Vec2>(middle(w));
        click(p.x, p.y, ui.router().window_of(w.control()).value_or(0));
    }
    void key(Key k, std::uint16_t mods = mod_none, char32_t character = 0) {
        Event e;
        e.key = k;
        e.mods = mods;
        e.codepoint = character;
        e.time = now;
        e.type = EventType::key_down;
        ui.handle(e);
        e.type = EventType::key_up;
        ui.handle(e);
        frame();
    }
    void type(std::string_view text) {
        Event e;
        e.type = EventType::text;
        e.text = text;
        e.time = now;
        ui.handle(e);
        frame();
    }
    /* The open layer, the last one shown. */
    Layer *layer() {
        const Vector<Control *> all = ui.router().roots(0);
        for (std::size_t i = all.size(); i-- > 0;)
            if (Widget *w = Widget::of(all[i]))
                if (Layer *l = w->as<Layer>()) return l;
        return nullptr;
    }
    MenuPanel *panel(std::size_t level = 0) {
        Layer *l = layer();
        return l && level < l->depth() ? l->popup(level)->as<MenuPanel>() : nullptr;
    }
    std::size_t triangles() {
        std::size_t n = 0;
        for (const DrawData &d : ui.frame(now).windows)
            for (const DrawList *l : d.lists) n += l->indices().size() / 3;
        return n;
    }
};

struct Heard {
    std::string log;
    std::function<void()> says(const char *what) {
        return [this, what] { log += std::string(what) + " "; };
    }
};

Menu numbered(Heard &heard, const char *name, int n) {
    Menu out;
    for (int i = 0; i < n; ++i) out.push_back(menu_item(std::string(name) + " " + std::to_string(i), heard.says("more")));
    return out;
}

}  // namespace

TEST(popups_menu_bar) {
    Program p;
    Heard heard;
    auto &bar = p.root->add<MenuBar>();
    bar->set_anchor(Anchor{0, 0, 1, 0});
    auto off = menu_item("Off", heard.says("off"));
    off->enabled = false;
    auto &file = bar.add_menu("File", {menu_item("Open", heard.says("open"), "ctrl+o"), separator(), off,
                                       submenu("More", {menu_item("Deep", heard.says("deep"))})});
    int opened = 0;
    auto &edit = bar.add_menu("Edit", {menu_item("Undo", heard.says("undo"))}, [&] { ++opened; });
    p.frame();
    p.key(Key::o, mod_ctrl | mod_primary, U'o');
    CHECK(heard.log == "open ");
    p.click_on(file);
    CHECK(bar.menu() && bar.opened() == &file && (file->states() & p.ui.styles().declare_state("checked")));
    p.frame();
    MenuPanel *panel = p.panel();
    CHECK(panel && static_cast<float>((*panel)->window_rect().y) >= static_cast<float>(file->window_rect().h));
    CHECK(panel && static_cast<float>((*panel)->rect().h) > 40.0f);
    CHECK(panel && panel->lines().size() == 3);
    // Over the other title: its menu, with the pointer alone.
    p.move_to(edit);
    p.frame();
    CHECK(bar.opened() == &edit && opened == 1);
    p.key(Key::left);
    CHECK(bar.opened() == &file);
    p.key(Key::down);
    p.key(Key::down);    // past the line and what is off
    p.key(Key::right);
    p.key(Key::enter);
    CHECK(heard.log == "open deep " && !bar.opened() && !bar.menu() && !p.layer());
    CHECK(bar.item("File/More/Deep") && bar.item("Edit/Undo") && !bar.item("File/Deep"));
    // A press beside it closes it.
    p.click_on(edit);
    p.click(200, 250);
    CHECK(!bar.opened() && !p.layer() && heard.log == "open deep ");
    // Escape, and a second press on the title.
    p.click_on(file);
    p.key(Key::escape);
    CHECK(!bar.opened() && !(file->states() & p.ui.styles().declare_state("checked")));
    p.click_on(file);
    p.click_on(file);
    CHECK(!bar.opened() && !p.layer());
    // The shortcuts go with the bar.
    bar.destroy();
    p.key(Key::o, mod_ctrl | mod_primary, U'o');
    CHECK(heard.log == "open deep ");
}

TEST(popups_lines_are_chosen_by_the_pointer) {
    Program p;
    Heard heard;
    auto checked = menu_item("Checked", heard.says("checked"));
    int refreshed = 0;
    checked->on_refresh = [&](MenuItem &i) {
        ++refreshed;
        i.checked = true;
    };
    Layer &layer = popup_menu(*p.root, {menu_item("One", heard.says("one")), checked}, vec2(10, 10));
    p.frame();
    CHECK(checked->checked && refreshed == 1);
    const ControlId id = layer.id();
    MenuPanel *panel = p.panel();
    CHECK(panel && as<basic::Rect>((*panel)->window_rect()).x == 10.0f);
    p.frame(1.0);
    p.move_to(*panel->lines()[1]);
    CHECK(panel->current() == panel->lines()[1]);
    p.click_on(*panel->lines()[1]);
    CHECK(heard.log == "checked " && !p.ui.tree().get(id) && refreshed == 2);
}

TEST(popups_submenu_by_pointer_and_keys) {
    Program p;
    Heard heard;
    auto &bar = p.root->add<MenuBar>();
    bar->set_anchor(Anchor{0, 0, 1, 0});
    auto &title = bar.add_menu("File", {submenu("More", {menu_item("one", heard.says("one")), menu_item("two", heard.says("two"))}),
                                        submenu("Even more", {menu_item("three", heard.says("three"))})});
    p.click_on(title);
    p.frame();
    Layer *layer = bar.menu();
    MenuPanel *panel = p.panel();
    CHECK(layer && panel);
    p.frame(1.0);
    p.move_to(*panel->lines()[0]);
    p.frame();
    CHECK_EQ(layer->depth(), 2);
    p.key(Key::right);
    CHECK(layer->depth() == 2 && layer->active() && layer->active() == p.panel(1));
    p.key(Key::down);
    // Back over the first menu, another submenu: the keys are the first one's again.
    p.frame(1.0);
    p.move_to(*panel->lines()[1]);
    p.frame();
    CHECK(layer->depth() == 2 && layer->active() == panel);
    p.key(Key::right);
    p.key(Key::left);
    CHECK(layer->depth() == 1 && layer->active() == panel);
    p.key(Key::right);
    p.key(Key::enter);
    CHECK(heard.log == "three " && !bar.opened());
}

TEST(popups_in_windows_of_their_own) {
    Screen screen;
    Program p(&screen, 200, 100);
    Heard heard;
    Menu items{menu_item("One", heard.says("one"))};
    Layer *layer = &popup_menu(*p.root, items, vec2(10, 10));
    p.frame();
    CHECK(layer->depth() == 1 && layer->popup_window(0) == 0 && screen.open.empty());    // it fits
    layer->close();
    items.push_back(submenu("More", numbered(heard, "More", 5)));
    for (const MenuItemRef &item : numbered(heard, "Item", 4)) items.push_back(item);
    layer = &popup_menu(*p.root, items, vec2(150, 60));
    p.frame();
    const WindowId n = layer->popup_window(0);
    Widget *panel = layer->popup(0);
    CHECK(n > 0 && p.ui.router().window_of(panel->control()) == n);
    CHECK(screen.rect_of_last.x == 150.0f && screen.rect_of_last.y == 60.0f);
    CHECK(p.triangles() > 0 && as<basic::Rect>((*panel)->rect()).x == 0.0f && as<basic::Rect>((*panel)->rect()).h > 100.0f);
    // The keys come to the menu's own window, and go on to the popup.
    const float width = as<basic::Rect>((*panel)->rect()).w;
    p.key(Key::down);
    p.key(Key::down);
    p.key(Key::right);
    CHECK(layer->depth() == 2 && layer->popup_window(1) > 0);
    CHECK(std::fabs(as<basic::Vec2>(layer->popup_place(1)).x - 150.0f - width) < 12.0f);
    const ControlId id = layer->id(), inside = panel->id();
    p.key(Key::enter);
    CHECK(heard.log == "more " && !p.ui.tree().get(id) && !p.ui.tree().get(inside) && screen.open.empty());
    // A press in the popup, and one beside it.
    layer = &popup_menu(*p.root, items, vec2(150, 60));
    p.frame();
    p.click(10, 12, layer->popup_window(0));
    CHECK(heard.log == "more one " && !p.layer() && screen.open.empty());
    popup_menu(*p.root, items, vec2(150, 60));
    p.click(5, 5);
    CHECK(!p.layer() && screen.open.empty());
    // Turning to another window.
    popup_menu(*p.root, items, vec2(150, 60));
    p.frame();
    Event blur;
    blur.type = EventType::window_blur;
    p.ui.handle(blur);
    CHECK(!p.layer() && screen.open.empty());
    // Near the end of the screen it opens upwards and to the left.
    screen.area = {0, -300, 200, 400};
    layer = &popup_menu(*p.root, items, vec2(190, 90));
    const auto at = as<basic::Vec2>(layer->popup_place(0));
    CHECK(at.x < 190.0f && at.y < 0.0f);
    layer->close();
    CHECK(screen.open.empty());
    // One that only is typed in stays inside.
    Layer &inner = make<Layer>(p.ui);
    inner.inside_only = true;
    Panel &big = make<Panel>(p.ui);
    big->set_size(vec2(500, 500));
    big->set_min_size(vec2(500, 500));
    inner.open();
    inner.put(big, rect(0, 0, 10, 10));
    CHECK(inner.popup_window(0) == 0 && screen.open.empty());
    inner.close();
    // What is open when the Ui ends goes with it.
    popup_menu(*p.root, items, vec2(150, 60));
    p.frame();
    CHECK(!screen.open.empty());
}

TEST(popups_close_with_their_window) {
    Program p;
    Heard heard;
    p.ui.set_window(1, vec2(200, 100), 1);
    auto &there = make<Root>(p.ui);
    there.show(1);
    Dialog &d = message(p.ui, "Sure?", "", {"No", "Yes"}, [&](int i) { heard.log += std::to_string(i) + " "; }, 1);
    auto &b = there.add<Button>("b");
    const ControlId menu = popup_menu(b, {menu_item("x")}, vec2(0, 0), heard.says("menu")).id();
    const ControlId other = popup_menu(*p.root, {menu_item("x")}, vec2(0, 0), heard.says("other")).id();
    const ControlId dialog = d.id();
    p.frame();
    p.ui.forget_window(1);
    p.frame();
    CHECK(heard.log == "menu -1 " && !p.ui.tree().get(dialog) && !p.ui.tree().get(menu) && p.ui.tree().get(other));
}

TEST(popups_dropdown) {
    Program p;
    std::vector<int> heard;
    auto &d = p.root->add<Dropdown>(Vector<std::string>{"one", "two", "-"}, 0, [&](int i) { heard.push_back(i); });
    d->set_position(vec2(20, 20));
    d->set_size(vec2(120, 0));
    p.click_on(d);
    CHECK(p.panel() && p.panel()->lines().size() == 3 && p.panel()->current() == p.panel()->lines()[0]);
    p.key(Key::down);
    p.key(Key::enter);
    CHECK((heard == std::vector<int>{1}) && d.value() == "two" && p.ui.router().focused() == &d.control());
    // The keys without the list, and the program's own setting.
    p.key(Key::down);
    p.key(Key::down);
    CHECK((heard == std::vector<int>{1, 2}) && d.selected() == 2);
    d.set_selected(-1);
    CHECK(d.value().empty() && heard.size() == 2);

    Vector<std::string> many;
    for (int i = 0; i < 100; ++i) many.push_back("item " + std::to_string(i));
    auto &long_one = p.root->add<Dropdown>(many, 90);
    long_one->set_position(vec2(20, 60));
    p.click_on(long_one);
    MenuPanel *panel = p.panel();
    p.frame();
    // What is chosen shows, though the list is longer than the window.
    const auto line = as<basic::Rect>((*panel->lines()[90])->window_rect());
    CHECK(line.y >= 0.0f && line.y + line.h <= 300.0f);
    p.key(Key::up);
    p.key(Key::enter);
    CHECK_EQ(long_one.selected(), 89);
}

TEST(popups_dialog) {
    Program p;
    std::vector<int> heard;
    auto &behind = p.root->add<Button>("behind", [&] { heard.push_back(100); });
    p.frame();
    p.ui.router().focus(behind.control());
    Dialog &d = message(p.ui, "Really?", "Quit", {"No", "Yes"}, [&](int i) { heard.push_back(i); });
    const ControlId id = d.id();
    p.frame();
    CHECK(d.body().children().size() == 1 && d.buttons().children().size() == 2);
    p.click_on(behind);
    CHECK(heard.empty());
    p.key(Key::enter);
    CHECK((heard == std::vector<int>{1}) && !p.ui.tree().get(id) && p.ui.router().focused() == &behind.control());
    message(p.ui, "Again?", "", {"OK"}, [&](int i) { heard.push_back(i); });
    p.key(Key::escape);
    CHECK((heard == std::vector<int>{1, -1}) && p.ui.router().focused() == &behind.control());

    Dialog &own = make<Dialog>(p.ui);
    bool cancelled = false;
    own.on_cancel = [&] { cancelled = true; };
    auto &ok = own.add_button("OK");
    own.open();
    p.click_on(ok);
    CHECK(!cancelled && heard.size() == 2);
}

TEST(popups_toasts) {
    Program p;
    Widget &t = toast(p.ui, "Saved", 1.0);
    const ControlId id = t.id();
    p.frame();
    CHECK(p.ui.tree().get(id) && p.ui.next_frame());
    p.frame(0.5);
    CHECK(p.ui.tree().get(id));
    p.frame(0.6);
    CHECK(!p.ui.tree().get(id) && !p.ui.next_frame());
}

TEST(popups_tooltips) {
    Program p;
    auto &b = p.root->add<Button>("H");
    b->set_position(vec2(10, 10));
    b.tooltip = "HHHH";
    auto &second = p.root->add<Button>("H");
    second->set_position(vec2(200, 10));
    second.tooltip = "HH";
    p.frame();
    const std::size_t plain = p.triangles();
    p.move_to(b);
    p.frame();
    const std::size_t hovered = p.triangles();
    p.frame(0.3);
    CHECK(!p.layer());
    p.frame(0.3);
    p.frame();
    CHECK(p.layer() && p.triangles() > hovered);
    // The next one comes sooner.
    p.move_to(second);
    p.frame();
    p.frame();
    CHECK(!p.layer());
    p.frame(0.15);
    CHECK(p.layer());
    p.move(300, 200);
    p.frame();
    p.frame();
    CHECK(!p.layer() && p.triangles() <= plain && !p.ui.next_frame());
    // A press takes it away.
    p.move_to(b);
    p.frame();
    p.frame(0.6);
    CHECK(p.layer());
    p.send(EventType::pointer_down, 15, 15);
    p.frame();
    CHECK(!p.layer());
    p.send(EventType::pointer_up, 15, 15);
    p.frame(1.0);
    CHECK(!p.layer());
    // What ends before its tooltip has none.
    p.move(300, 200);
    p.frame();
    p.move_to(b);
    p.frame();
    b.destroy();
    p.frame(0.6);
    CHECK(!p.layer());
    // A control that is no widget, too.
    Control &plain_one = p.ui.tree().create();
    plain_one.set_position(vec2(10, 60));
    plain_one.set_size(vec2(40, 20));
    p.ui.tree().add_child(p.root->control(), plain_one);
    set_tooltip(p.ui, plain_one, "HH");
    for (const bool there : {true, false}) {
        p.move(20, 70);
        p.frame();
        p.frame(0.6);
        CHECK(!!p.layer() == there);
        p.move(300, 200);
        p.frame();
        set_tooltip(p.ui, plain_one, {});
    }
}

TEST(popups_menu_button) {
    Program p;
    Heard heard;
    auto &b = p.root->add<MenuButton>("HH", Menu{menu_item("One", heard.says("one"))});
    b.on_press = heard.says("press");
    p.click_on(b);
    p.frame();
    CHECK(p.panel() && as<basic::Rect>((*p.panel())->window_rect()).y >= as<basic::Rect>(b->window_rect()).h);
    p.click_on(*p.panel()->lines()[0]);
    CHECK(heard.log == "press one " && !p.layer());
    b.on_press = [&] { b.destroy(); };
    p.click_on(b);
    CHECK(!p.layer());
}

TEST(popups_may_end_in_their_own_calls) {
    Program p;
    auto &bar = p.root->add<MenuBar>();
    bar->set_anchor(Anchor{0, 0, 1, 0});
    MenuTitle *title = &bar.add_menu("File", {menu_item("Quit", [&] { bar.destroy(); })});
    p.click_on(*title);
    p.click_on(*p.panel()->lines()[0]);
    CHECK(!p.layer() && p.root->children().empty());

    auto &other = p.root->add<MenuBar>();
    other->set_anchor(Anchor{0, 0, 1, 0});
    title = &other.add_menu("File", {menu_item("x")}, [&] { other.destroy(); });
    p.click_on(*title);
    CHECK(!p.layer() && p.root->children().empty());

    // The bar goes while its menu is open.
    auto &third = p.root->add<MenuBar>();
    third->set_anchor(Anchor{0, 0, 1, 0});
    title = &third.add_menu("File", {menu_item("x")});
    p.click_on(*title);
    third.destroy();
    p.frame();
    p.key(Key::right);
    p.key(Key::escape);
    CHECK(!p.layer());

    auto &d = p.root->add<Dropdown>(Vector<std::string>{"a", "b"});
    d.on_change = [&](int) { d.destroy(); };
    p.click_on(d);
    p.click_on(*p.panel()->lines()[1]);
    CHECK(!p.layer() && p.root->children().empty());

    // ... and while its list is open.
    auto &gone = p.root->add<Dropdown>(Vector<std::string>{"a", "b"});
    p.click_on(gone);
    gone.destroy();
    p.frame();
    p.click_on(*p.panel()->lines()[1]);
    CHECK(!p.layer());

    int heard = 0;
    Layer &layer = popup_menu(*p.root, {menu_item("x", [&] { p.root->clear(); })}, vec2(0, 0));
    layer.on_closed = [&] { ++heard; };
    p.click_on(*p.panel()->lines()[0]);
    CHECK_EQ(heard, 1);

    Dialog &dialog = message(p.ui, "?", "", {"OK"}, [&](int) { p.root->destroy(); });
    const ControlId id = dialog.id();
    p.key(Key::enter);
    CHECK(!p.ui.tree().get(id));
}

TEST(popups_key_names) {
    Shortcut s;
    CHECK(parse_shortcut("Ctrl+Shift+Z", s) && s.character == U'z' && s.mods == (mod_primary | mod_shift));
    CHECK(parse_shortcut("ctrl++", s) && s.character == U'+' && s.mods == mod_primary);
    CHECK(parse_shortcut("alt+Page_Up", s) && s.key == Key::page_up && s.character == 0);
    CHECK(parse_shortcut("\xc3\xa9", s) && s.character == 0xE9);
    for (const char *no : {"", "ctrl+", "hyper+a", "ctrl+nothing"}) CHECK(!parse_shortcut(no, s));
    CHECK(shortcut_text("ctrl+shift+z") == "Ctrl+Shift+Z" && shortcut_text("alt+page_up") == "Alt+Page_up");
}

TEST(popups_in_forms) {
    register_widget<MenuBar>();
    register_widget<MenuButton>();
    register_widget<Dropdown>();
    Ui ui;
    const std::string text = R"({
  "format": "finlet.ui",
  "version": 1,
  "root": {"type": "VBox", "children": [
    {"type": "MenuBar", "name": "bar", "menus": [{"text": "File", "items": [
      {"text": "Open", "shortcut": "ctrl+o"}, {"text": "-"}, {"text": "Grid", "checked": true, "enabled": false},
      {"text": "Recent", "items": []}, {"text": "More", "items": [{"text": "Deep"}]}]}]},
    {"type": "MenuButton", "name": "button", "text": "Add", "items": [{"text": "Node"}]},
    {"type": "Dropdown", "options": ["a", "b"], "selected": 1}
  ]}
})";
    Form form = load_form(ui, text);
    CHECK(form);
    MenuBar *bar = form.get<MenuBar>("bar");
    CHECK(bar && bar->titles().size() == 1 && bar->item("File/More/Deep"));
    CHECK(bar->item("File/Grid")->checked && !bar->item("File/Grid")->enabled && bar->item("File/Recent")->items);
    CHECK_EQ(ui.router().shortcuts().size(), 1);
    CHECK(form.get<MenuButton>("button")->item("Node"));
    const std::string saved = save_form(*form.root);
    Form again = load_form(ui, saved);
    CHECK(again && save_form(*again.root) == saved);
    for (const char *part : {"\"shortcut\"", "\"checked\"", "\"enabled\"", "\"menus\"", "\"options\"", "\"selected\""})
        CHECK(saved.find(part) != std::string::npos);
    CHECK(!load_form(ui, R"({"format": "finlet.ui", "version": 1, "root": {"type": "MenuButton",
        "items": [{"text": "x", "shortcut": "hyper+x"}]}})"));
}

TEST(popups_combo_box_is_searched) {
    Screen screen;    // (its list stays in the window, whatever the platform has)
    Program p(&screen, 400, 200);
    Vector<int> heard;
    auto &c = p.root->add<ComboBox>(Vector<std::string>{"Apple", "Banana", "Cherry", "\xC3\x89t\xC3\xA9"}, 0, [&](int i) { heard.push_back(i); });
    c.free = true;
    c->set_size(vec2(200, 0));
    p.click_on(c);
    CHECK(p.layer() && screen.open.empty());
    p.type("AN");
    p.key(Key::enter);
    CHECK(c.value() == "Banana" && heard == Vector<int>{1} && !p.layer());
    CHECK(c->states() & state::focus);
    p.key(Key::enter);
    p.type("Durian");
    p.key(Key::enter);
    CHECK(c.value() == "Durian" && c.selected() == -1 && (heard == Vector<int>{1, -1}));
    p.click_on(c);
    p.key(Key::down);
    p.key(Key::enter);
    CHECK(c.value() == "Banana");
    p.click_on(c);
    p.type("\xC3\xA9T");    // (small and capital letters are the same)
    p.key(Key::enter);
    CHECK(c.selected() == 3);
    p.click_on(c);
    const auto r = as<basic::Rect>(c->window_rect());
    p.click(50.0f, r.y + r.h + 55.0f);
    CHECK(c.value() == "Apple" && !p.layer());
    c.type_in("Durian");
    p.key(Key::down);
    CHECK(c.value() == "Apple" && c.selected() == 0);

    // It may end while its list is open, and by what it says.
    p.click_on(c);
    c.on_change = [&](int) { c.destroy(); };
    p.type("ch");
    const ControlId id = c.id();
    p.key(Key::enter);
    CHECK(!p.ui.tree().get(id) && !p.layer());

    auto &saved = make<ComboBox>(p.ui, Vector<std::string>{"x"});
    saved.free = true;
    saved.type_in("mine");
    const std::string text = save_form(saved);
    Form form = load_form(p.ui, text);
    CHECK(form && form.root->as<ComboBox>()->value() == "mine" && save_form(*form.root) == text);
}
