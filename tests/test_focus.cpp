/* The focus, keys, shortcuts and text. */
#include "finlet/scroll.hpp"
#include "pointing.hpp"

using namespace pointing;

namespace {

/* root r with a, b and c, focusable, one above another: 100 x 20 at y 0, 50, 100. */
struct Ui : Pointing {
    Control &root = make('r', nullptr, 0, 0, 300, 300);
    Control &a = field('a', &root, 0, 0);
    Control &b = field('b', &root, 0, 50);
    Control &c = field('c', &root, 0, 100);

    Control &field(char name, Control *parent, float x, float y) {
        Control &made = make(name, parent, x, y, 100, 20);
        made.set_focusable(true);
        return made;
    }
    bool press(Key key, std::uint16_t mods = mod_none, bool repeat = false, char32_t codepoint = 0) {
        Event e;
        e.type = EventType::key_down;
        e.key = key;
        e.mods = mods;
        e.repeat = repeat;
        e.codepoint = codepoint;
        return router.handle(e);
    }
    bool let_go(Key key) {
        Event e;
        e.type = EventType::key_up;
        e.key = key;
        return router.handle(e);
    }
    bool tap(Key key, std::uint16_t mods = mod_none) {
        const bool took = press(key, mods);
        CHECK(let_go(key) == took);
        return took;
    }
    char at(WindowId window = 0) const {
        const Control *f = router.focused(window);
        return f ? Log::name(*f) : '-';
    }
    void takes(char name, ControlEventKind kind) {
        log.on = [=](Control &control, const ControlEvent &e) { return Log::name(control) == name && e.kind == kind; };
    }
};

struct Ran : ShortcutDelegate {
    std::string log;
    char refuses = 0;
    std::function<void()> also;
    bool shortcut(ShortcutId, const Shortcut &s, WindowId) override {
        const char name = static_cast<char>(s.user);
        log += name;
        if (also) also();
        return name != refuses;
    }
};

Shortcut on(char32_t character, std::uint16_t mods, char name, ControlId scope = {}) {
    Shortcut s;
    s.character = character;
    s.mods = mods;
    s.scope = scope;
    s.user = static_cast<std::uint64_t>(name);
    return s;
}

}  // namespace

// ---- the focus ----

TEST(focus_and_blur_come_in_pairs) {
    Ui u;
    CHECK_EQ(u.at(), '-');
    CHECK(u.router.focus(u.a) && u.router.focus(u.b) && u.router.focus(u.b));
    CHECK(same(u.took(), "a:focus a:blur b:focus"));
    CHECK(u.router.is_focused(u.b) && !u.router.is_focused(u.a));
    u.router.clear_focus();
    CHECK(same(u.took(), "b:blur"));
    CHECK_EQ(u.at(), '-');
}

TEST(focus_refuses_what_cannot_have_it) {
    Ui u;
    CHECK(!u.router.focus(u.root));                  // not focusable
    u.a.set_disabled(true);
    CHECK(!u.router.focus(u.a));
    u.root.set_visible(false);
    CHECK(!u.router.focus(u.b));
    u.root.set_visible(true);
    CHECK(u.tree.detach(u.b) && !u.router.focus(u.b));
    Control &dialog = u.make('d', nullptr, 0, 0, 100, 100);
    dialog.set_modal(true);
    CHECK(!u.router.focus(u.c));
    Control &ok = u.field('k', &dialog, 0, 0);
    CHECK(u.router.focus(ok));
}

TEST(focus_is_lost_with_a_blur) {
    for (int how = 0; how < 5; ++how) {
        Ui u;
        u.router.focus(u.a);
        u.took();
        if (how == 0) u.a.set_disabled(true);
        if (how == 1) u.root.set_visible(false);
        if (how == 2) CHECK(u.tree.detach(u.a));
        if (how == 3) CHECK(u.router.remove_root(u.root));
        if (how == 4) u.make('d', nullptr, 0, 0, 10, 10).set_modal(true);
        u.router.update(0);
        CHECK(same(u.took(), "a:blur"));
        CHECK_EQ(u.at(), '-');
    }
    Ui u;
    u.router.focus(u.a);
    u.took();
    CHECK(u.tree.destroy(u.a));                      // hears ControlDelegate::destroyed instead
    CHECK_EQ(u.at(), '-');
    u.router.update(0);
    CHECK(same(u.took(), ""));
}

TEST(focus_by_a_press) {
    Ui u;
    Control &label = u.make('l', &u.b, 10, 5, 20, 10);
    u.down(5, 5);
    CHECK(same(u.took(), "a:focus r:down/c a:down r:down/b"));
    u.up(5, 5);
    u.down(12, 57);                                  // on the label in b
    CHECK_EQ(u.at(), 'b');
    u.up(12, 57);
    u.down(200, 200);                                // on nothing that takes it: it stays
    u.up(200, 200);
    CHECK_EQ(u.at(), 'b');
    u.router.focus(u.a);
    label.set_disabled(true);
    u.down(12, 57);
    CHECK_EQ(u.at(), 'a');
}

TEST(focus_handlers_may_move_it_or_destroy) {
    Ui u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (&c == &u.a && e.kind == ControlEventKind::blur) u.router.focus(u.c);
        return false;
    };
    u.router.focus(u.a);
    CHECK(!u.router.focus(u.b));                     // its handler gave it to another
    CHECK(same(u.took(), "a:focus a:blur c:focus"));

    Ui v;
    v.log.on = [&](Control &c, const ControlEvent &e) {
        return &c == &v.a && e.kind == ControlEventKind::blur && v.tree.destroy(v.b);
    };
    v.router.focus(v.a);
    CHECK(v.down(5, 55));                            // b is gone before its down
    CHECK(same(v.took(), "a:focus a:blur"));
    CHECK(v.up(5, 55));
}

TEST(focus_each_window_has_its_own) {
    Ui u;
    u.router.set_window_size(1, vec2(100, 100));
    Control &other = u.tree.create(LayoutKind::place, &u.logs);
    other.set_user('o');
    other.set_focusable(true);
    CHECK(u.router.add_root(other, 1));
    CHECK(u.router.focus(u.a) && u.router.focus(other));
    CHECK(u.at() == 'a' && u.at(1) == 'o');
    u.took();
    Event e;
    e.type = EventType::key_down;
    e.key = Key::a;
    e.window = 1;
    u.router.handle(e);
    CHECK(same(u.took(), "o:key"));
    u.router.forget_window(1);
    CHECK(same(u.took(), "o:blur"));
}

TEST(focus_scrolls_into_view) {
    Ui u;
    Control &scroll = u.make('s', &u.root, 150, 0, 100, 50, LayoutKind::scroll);
    Control &box = u.make('x', &scroll, 0, 0, 0, 0);
    box.set_min_size(vec2(50, 400));
    Control &far = u.field('f', &box, 0, 200);
    CHECK(u.router.focus(far));                      // laid out first
    CHECK(is(scroll.scroll_offset(), 0, 170));
}

// ---- moving it ----

TEST(tab_goes_round_in_tree_order) {
    Ui u;
    Control &d = u.field('d', &u.a, 0, 0);           // inside a: after it
    CHECK(u.tap(Key::tab));
    CHECK_EQ(u.at(), 'a');
    CHECK(u.router.focus_visible());
    std::string order;
    for (int i = 0; i < 4; ++i) {
        u.tap(Key::tab);
        order += u.at();
    }
    CHECK(same(order, "dbca"));
    u.tap(Key::tab, mod_shift);
    CHECK_EQ(u.at(), 'c');
    d.set_disabled(true);
    u.b.set_visible(false);
    u.tap(Key::tab);
    u.tap(Key::tab);
    CHECK_EQ(u.at(), 'c');
    CHECK(!u.tap(Key::tab, mod_ctrl) && !u.tap(Key::tab, mod_alt));
    u.router.clear_focus();
    u.tap(Key::tab, mod_shift);
    CHECK_EQ(u.at(), 'c');
    u.down(5, 5);
    CHECK(!u.router.focus_visible());
}

TEST(tab_stays_in_a_modal_root) {
    Ui u;
    u.router.focus(u.a);
    Control &dialog = u.make('d', nullptr, 0, 0, 100, 100);
    dialog.set_modal(true);
    CHECK(!u.tap(Key::tab));
    u.field('k', &dialog, 0, 0);
    CHECK(u.tap(Key::tab) && u.tap(Key::tab));
    CHECK_EQ(u.at(), 'k');
}

TEST(arrows_go_to_the_nearest_that_way) {
    Ui u;
    u.field('s', &u.root, 150, 45);
    CHECK(!u.tap(Key::down));                        // only from a focused control
    u.router.focus(u.a);
    CHECK(u.tap(Key::down));
    CHECK_EQ(u.at(), 'b');
    CHECK(u.tap(Key::right));
    CHECK_EQ(u.at(), 's');
    CHECK(!u.tap(Key::right));
    CHECK(u.tap(Key::left));
    CHECK_EQ(u.at(), 'b');
    CHECK(u.tap(Key::down) && !u.tap(Key::down));
    CHECK_EQ(u.at(), 'c');
    CHECK(u.press(Key::up) && u.press(Key::up, mod_none, true));   // it repeats
    CHECK_EQ(u.at(), 'a');
}

TEST(arrows_go_to_a_named_neighbor) {
    Ui u;
    u.a.set_neighbor(Arrow::down, u.c.id());
    u.router.focus(u.a);
    CHECK(u.router.move_focus(0, Arrow::down));
    CHECK_EQ(u.at(), 'c');
    u.router.focus(u.a);
    u.c.set_disabled(true);
    CHECK(!u.tap(Key::down));
    CHECK_EQ(u.at(), 'a');
    CHECK(u.tree.destroy(u.c));                      // gone: the nearest again
    CHECK(u.tap(Key::down));
    CHECK_EQ(u.at(), 'b');
}

// ---- keys ----

TEST(keys_go_to_the_focus_in_phases) {
    Ui u;
    CHECK(!u.tap(Key::x));
    u.router.focus(u.a);
    u.took();
    CHECK(!u.tap(Key::x));
    CHECK(same(u.took(), "r:key/c a:key r:key/b"));
    u.takes('a', ControlEventKind::key);
    CHECK(u.tap(Key::x));
    CHECK(same(u.took(), "r:key/c a:key r:key_up/c a:key_up r:key_up/b"));
    CHECK(u.log.last.key == Key::x);
}

TEST(keys_confirm_and_dismiss_once) {
    Ui u;
    u.router.focus(u.a);
    u.took();
    CHECK(!u.press(Key::enter));
    CHECK(same(u.took(), "r:key/c a:key r:key/b r:confirm/c a:confirm"));   // no bubble
    u.takes('a', ControlEventKind::confirm);
    CHECK(u.tap(Key::space) && u.tap(Key::kp_enter));
    CHECK(!u.tap(Key::enter, mod_alt));
    CHECK(u.press(Key::enter));
    u.router.focus(u.b);
    u.takes('b', ControlEventKind::confirm);
    u.took();
    CHECK(u.press(Key::enter, mod_none, true));      // still the UI's
    CHECK(u.press(Key::enter));                      // a platform that does not say it repeats
    CHECK(u.took().find("confirm") == std::string::npos);
    CHECK(u.let_go(Key::enter));
    CHECK(u.tap(Key::enter));
    u.takes('r', ControlEventKind::dismiss);
    u.took();
    CHECK(u.tap(Key::escape));
    CHECK(u.took().find("r:dismiss/c") != std::string::npos);
    CHECK(u.router.dismiss() && !u.router.confirm());
}

TEST(keys_the_program_saw_pressed_are_released_to_it) {
    Ui u;
    CHECK(!u.press(Key::left));                      // no focus: the game's
    u.router.focus(u.a);
    u.takes('a', ControlEventKind::key);
    CHECK(u.press(Key::left, mod_none, true));       // a field may use the repeats
    CHECK(u.log.last.repeat);
    CHECK(!u.let_go(Key::left));
}

TEST(keys_a_blurred_window_forgets_them) {
    Ui u;
    u.router.focus(u.a);
    u.takes('a', ControlEventKind::key);
    CHECK(u.press(Key::x));
    u.router.handle(u.event(EventType::window_blur, 0, 0, 0));
    CHECK_EQ(u.at(), 'a');                           // the window's focus stays
    CHECK(!u.let_go(Key::x));
}

TEST(keys_whose_handler_destroys_the_ui) {
    Ui u;
    u.router.focus(u.a);
    u.log.on = [&](Control &c, const ControlEvent &e) {
        return &c == &u.a && e.kind == ControlEventKind::confirm && u.tree.destroy(u.root);
    };
    CHECK(u.press(Key::enter));
    CHECK(u.press(Key::enter, mod_none, true));
    CHECK(u.let_go(Key::enter));
    CHECK(!u.tap(Key::enter));
}

TEST(keys_escape_ends_a_drag_and_drop) {
    Ui u;
    u.down(5, 5);
    CHECK(u.router.start_drag(u.a, 1));
    u.took();
    CHECK(u.press(Key::escape));
    CHECK(u.router.drags().empty());
    CHECK(same(u.took(), "a:end"));
    CHECK(u.press(Key::escape, mod_none, true));
    CHECK(u.took().find("dismiss") == std::string::npos);
    CHECK(u.let_go(Key::escape));
}

TEST(text_and_composition_go_to_the_focus) {
    Ui u;
    Event e;
    e.type = EventType::text;
    e.text = "\xe3\x81\x82";
    CHECK(!u.router.handle(e));
    u.router.focus(u.a);
    u.took();
    std::string got;
    u.log.on = [&](Control &c, const ControlEvent &x) {
        if (&c != &u.a) return false;
        got += x.text;
        return true;
    };
    CHECK(u.router.handle(e));
    CHECK(same(got, "\xe3\x81\x82"));
    e.type = EventType::composition;
    e.cursor = 1;
    e.selection_length = 2;
    CHECK(u.router.handle(e));
    CHECK(same(u.took(), "r:text/c a:text r:compose/c a:compose"));
    CHECK(u.log.last.cursor == 1 && u.log.last.selection_length == 2);
}

// ---- shortcuts ----

TEST(shortcut_matches_the_layout_and_the_modifiers) {
    const auto hit = [](const Shortcut &s, Key key, char32_t codepoint, int mods) {
        Event e;
        e.key = key;
        e.codepoint = codepoint;
        e.mods = static_cast<std::uint16_t>(mods);
        return Shortcuts::matches(s, e);
    };
    const Shortcut undo = on(U'Z', mod_primary, 'u');
    CHECK(hit(undo, Key::z, U'z', mod_ctrl | mod_primary));
    CHECK(hit(undo, Key::z, U'z', mod_super | mod_primary));           // macOS
    CHECK(hit(undo, Key::w, U'z', mod_ctrl | mod_primary));            // a French layout
    CHECK(!hit(undo, Key::z, U'w', mod_ctrl | mod_primary));
    CHECK(hit(undo, Key::z, 0x44f, mod_ctrl | mod_primary));           // a Russian one
    CHECK(hit(undo, Key::z, 0, mod_ctrl | mod_primary));
    CHECK(!hit(undo, Key::z, U'z', mod_none) && !hit(undo, Key::z, U'z', mod_ctrl));
    CHECK(!hit(undo, Key::z, U'z', mod_ctrl | mod_primary | mod_shift));
    CHECK(!hit(undo, Key::z, U'z', mod_ctrl | mod_super | mod_primary));
    const Shortcut ctrl = on(U'z', mod_ctrl, 'c');
    CHECK(hit(ctrl, Key::z, U'z', mod_ctrl | mod_primary) && hit(ctrl, Key::z, U'z', mod_ctrl));
    CHECK(!hit(ctrl, Key::z, U'z', mod_super | mod_primary));
    CHECK(hit(on(U'/', 0, 's'), Key::slash, U'/', 0) && hit(on(U'2', 0, 's'), Key::digit2, 0xe9, 0));
    Shortcut f5;
    f5.key = Key::f5;
    CHECK(hit(f5, Key::f5, 0, 0) && !hit(f5, Key::f6, 0, 0));
    Ran ran;
    Shortcuts none;
    CHECK(none.add({}, ran) == 0 && none.size() == 0);
}

TEST(shortcut_the_nearest_scope_wins) {
    Ui u;
    Ran ran;
    Shortcuts &all = u.router.shortcuts();
    all.add(on(U'x', 0, 'g'), ran);
    all.add(on(U'x', 0, 'r', u.root.id()), ran);
    const ShortcutId first = all.add(on(U'x', 0, 'a', u.a.id()), ran);
    const ShortcutId last = all.add(on(U'x', 0, 'A', u.a.id()), ran);
    u.router.focus(u.a);
    CHECK(u.tap(Key::x));
    CHECK(all.remove(last) && !all.remove(last));
    u.tap(Key::x);
    ran.refuses = 'a';
    u.tap(Key::x);                                   // the next one out
    all.remove(first);
    u.tap(Key::x);
    u.router.clear_focus();
    u.tap(Key::x);
    CHECK(same(ran.log, "Aaarrg"));
    CHECK(u.press(Key::x) && u.press(Key::x, mod_none, true));   // it repeats
}

TEST(shortcut_comes_after_the_controls_and_before_the_focus) {
    Ui u;
    Ran ran;
    Shortcut tab;
    tab.key = Key::tab;
    tab.user = 't';
    u.router.shortcuts().add(tab, ran);
    u.router.focus(u.a);
    CHECK(u.tap(Key::tab));
    CHECK_EQ(u.at(), 'a');
    CHECK(same(ran.log, "t"));
    u.takes('a', ControlEventKind::key);
    CHECK(u.tap(Key::tab));
    CHECK(same(ran.log, "t"));
}

TEST(shortcut_goes_with_its_scope) {
    Ui u;
    Ran ran;
    Shortcuts &all = u.router.shortcuts();
    all.add(on(U'x', 0, 'a', u.a.id()), ran);
    all.add(on(U'x', 0, 'r', u.root.id()), ran);
    u.router.focus(u.a);
    ran.refuses = 'a';
    ran.also = [&] { u.tree.destroy(u.root); };      // while the others still wait
    CHECK(!u.press(Key::x));
    CHECK(same(ran.log, "a"));
    u.press(Key::x);
    CHECK_EQ(all.size(), 0);
}

// ---- a scroll's keys ----

TEST(scroll_by_keys) {
    Ui u;
    ScrollDelegate scrolls;
    Control &scroll = u.make('s', &u.root, 150, 0, 100, 100, LayoutKind::scroll, &scrolls);
    Control &box = u.make('x', &scroll, 0, 0, 0, 0);
    box.set_min_size(vec2(50, 400));
    Control &item = u.field('i', &box, 0, 0);
    u.router.focus(item);
    CHECK(u.tap(Key::page_down));
    CHECK(is(scroll.scroll_offset(), 0, 75));
    CHECK(u.tap(Key::end));
    CHECK(is(scroll.scroll_offset(), 0, 300));
    CHECK(!u.tap(Key::end));                         // it cannot: not its key
    CHECK(u.tap(Key::page_up));
    CHECK(is(scroll.scroll_offset(), 0, 225));
    CHECK(!u.tap(Key::home, mod_ctrl));
    CHECK(u.tap(Key::home));
    CHECK(is(scroll.scroll_offset(), 0, 0));
    u.takes('i', ControlEventKind::key);
    CHECK(u.tap(Key::end));                          // the item uses it
    CHECK(is(scroll.scroll_offset(), 0, 0));
    u.log.on = nullptr;
    box.set_min_size(vec2(400, 50));
    scroll.set_scroll_axes(true, false);
    u.router.layout(0);
    CHECK(u.tap(Key::end));
    CHECK(is(scroll.scroll_offset(), 300, 0));
    CHECK(u.tree.destroy(u.root));                   // before `scrolls`
}
