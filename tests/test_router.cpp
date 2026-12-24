/* Pointer input: transforms, hit testing, hover, presses, capture and phases. */
#include <functional>
#include <string>

#include "controls.hpp"
#include "finlet/router.hpp"
#include "pointing.hpp"

using namespace controls;

namespace {

/* Logs "name kind phase" for each event; names are Control::user characters. */
struct Log : ControlDelegate {
    std::string text;
    ControlEvent last;
    std::function<bool(Control &, const ControlEvent &)> on;
    std::function<bool(Control &, Vec2)> point;

    static char name(const Control &c) { return static_cast<char>(c.user()); }

    bool event(Control &c, const ControlEvent &e) override {
        static constexpr const char *kinds[] = {"enter", "exit", "down", "up", "click", "drag", "cancel", "wheel"};
        if (e.kind > ControlEventKind::wheel) return false;   // test_gestures.cpp has the others
        if (!text.empty()) text += ' ';
        text += name(c);
        text += ':';
        text += kinds[static_cast<int>(e.kind)];
        text += e.phase == Phase::capture ? "/c" : e.phase == Phase::bubble ? "/b" : "";
        last = e;
        return on && on(c, e);
    }
    bool has_point(Control &c, Vec2 p) override { return point ? point(c, p) : ControlDelegate::has_point(c, p); }
    std::string take() { return std::exchange(text, {}); }
};

/* root r (0, 0) 300 x 300 > m (20, 20) 200 x 200 > l (30, 30) in the window, 50 x 50. */
struct Ui {
    Log log;
    Tree tree;
    Router router{tree};
    Control &root = make('r', nullptr, 0, 0, 300, 300);
    Control &mid = make('m', &root, 20, 20, 200, 200);
    Control &leaf = make('l', &mid, 10, 10, 50, 50);

    Ui() {
        router.set_window_size(0, vec2(400, 300));
        CHECK(router.add_root(root));
    }
    Control &make(char name, Control *parent, float x, float y, float w, float h,
                  LayoutKind kind = LayoutKind::place) {
        Control &c = tree.create(kind, &log);
        c.set_user(static_cast<std::uint64_t>(name));
        c.set_position(vec2(x, y));
        c.set_size(vec2(w, h));
        if (parent) tree.add_child(*parent, c);
        return c;
    }

    static Event event(EventType type, float x, float y, std::uint64_t pointer = 0) {
        Event e;
        e.type = type;
        e.pos = {x, y};
        e.pointer = pointer;
        e.kind = pointer ? PointerKind::touch : PointerKind::mouse;
        return e;
    }
    bool move(float x, float y, std::uint64_t pointer = 0) {
        return router.handle(event(EventType::pointer_move, x, y, pointer));
    }
    bool down(float x, float y, std::uint64_t pointer = 0, PointerButton b = PointerButton::left) {
        Event e = event(EventType::pointer_down, x, y, pointer);
        e.button = b;
        return router.handle(e);
    }
    bool up(float x, float y, std::uint64_t pointer = 0, PointerButton b = PointerButton::left) {
        Event e = event(EventType::pointer_up, x, y, pointer);
        e.button = b;
        return router.handle(e);
    }
    std::string took() { return log.take(); }
    char at(float x, float y) {
        router.layout(0);
        const Control *c = router.hit_test(0, vec2(x, y));
        return c ? Log::name(*c) : '-';
    }
};

bool same(const std::string &got, const char *want) {
    if (got == want) return true;
    std::printf("  got \"%s\"\n  expected \"%s\"\n", got.c_str(), want);
    return false;
}

}  // namespace

// ---- transforms ----

TEST(transform_follows_positions_and_scale) {
    Ui u;
    u.router.layout(0);
    CHECK(is(u.leaf.window_rect(), 30, 30, 50, 50));
    CHECK(is(u.leaf.from_window(vec2(40, 45)), 10, 15));
    CHECK(is(u.leaf.to_window(vec2(10, 15)), 40, 45));
    CHECK(u.mid.set_scale(2));
    CHECK(is(u.mid.window_rect(), -80, -80, 400, 400));   // about its middle, (120, 120)
    CHECK(is(u.leaf.window_rect(), -60, -60, 100, 100));
    CHECK(u.mid.set_pivot(vec2(0, 0)));
    CHECK(is(u.leaf.window_rect(), 40, 40, 100, 100));
    CHECK(is(u.leaf.from_window(vec2(60, 50)), 10, 5));
    CHECK(is(u.mid.rect(), 20, 20, 200, 200));            // the layout does not see it
}

TEST(transform_goes_through_a_design_size) {
    Ui u;
    CHECK(u.root.set_design_size(vec2(200, 100)));
    u.root.set_scale_mode(ScaleMode::fit);                 // 2 times, 50 down
    u.router.layout(0);
    CHECK(is(u.leaf.window_rect(), 60, 110, 100, 100));
    CHECK_EQ(u.at(61, 111), 'l');
    CHECK_EQ(u.at(61, 10), '-');                            // the empty band
    u.move(70, 120);
    CHECK(is(u.log.last.pos, 5, 5));
}

TEST(scale_and_pivot_refuse_bad_values) {
    Ui u;
    CHECK(!u.leaf.set_scale(0) && !u.leaf.set_scale(-1) && !u.leaf.set_scale(NAN));
    CHECK(!u.leaf.set_pivot(vec2(NAN, 0)));
    CHECK(u.leaf.scale() == 1 && equal(u.leaf.pivot(), vec2(0.5f, 0.5f)));
}

// ---- hit testing ----

TEST(hit_finds_the_topmost_control) {
    Ui u;
    CHECK_EQ(u.at(40, 40), 'l');
    CHECK_EQ(u.at(80, 80), 'm');       // the right and bottom edges are outside
    CHECK_EQ(u.at(250, 250), 'r');
    CHECK_EQ(u.at(350, 250), '-');
    CHECK_EQ(u.at(NAN, 10), '-');
    Control &over = u.make('o', &u.mid, 10, 10, 50, 50);
    CHECK_EQ(u.at(40, 40), 'o');       // a later child is on top
    u.leaf.set_z(1);
    CHECK_EQ(u.at(40, 40), 'l');
    over.set_z(2);
    CHECK_EQ(u.at(40, 40), 'o');
    over.set_visible(false);
    CHECK_EQ(u.at(40, 40), 'l');
}

TEST(hit_reaches_children_outside_their_parent_unless_it_clips) {
    Ui u;
    u.leaf.set_position(vec2(190, 10));    // 210..260 in the window, the parent ends at 220
    CHECK_EQ(u.at(240, 40), 'l');
    u.mid.set_clips(true);
    CHECK_EQ(u.at(240, 40), 'r');
    CHECK_EQ(u.at(215, 40), 'l');
    CHECK(u.make('s', &u.root, 0, 0, 1, 1, LayoutKind::scroll).clips());
}

TEST(hit_a_child_of_negative_z_is_behind_its_parent) {
    Ui u;
    u.leaf.set_position(vec2(190, 10));
    u.leaf.set_z(-1);
    CHECK_EQ(u.at(215, 40), 'm');
    CHECK_EQ(u.at(240, 40), 'l');          // still over the root
    u.mid.set_takes_pointer(false);
    CHECK_EQ(u.at(215, 40), 'l');
    Control &front = u.make('f', &u.mid, 0, 0, 10, 10);
    Vector<Control *> order;
    CHECK_EQ(u.mid.paint_order(order), 1);
    CHECK(order.size() == 2 && order[0] == &u.leaf && order[1] == &front);
}

TEST(hit_goes_through_controls_that_take_no_pointer) {
    Ui u;
    u.mid.set_takes_pointer(false);
    CHECK_EQ(u.at(100, 100), 'r');
    CHECK_EQ(u.at(40, 40), 'l');           // its children still take it
}

TEST(hit_asks_the_delegate_for_the_shape) {
    Ui u;
    u.log.point = [&](Control &c, Vec2 p) {
        CHECK(!u.tree.detach(c));          // the tree does not change under the walk
        if (&c != &u.leaf) return true;
        const float x = float(p.x) - 25, y = float(p.y) - 25;
        return x * x + y * y < 25 * 25;
    };
    CHECK_EQ(u.at(31, 31), 'm');
    CHECK_EQ(u.at(55, 55), 'l');
}

TEST(hit_follows_the_scale) {
    Ui u;
    u.leaf.set_scale(2);                    // 5..105 in the window
    CHECK_EQ(u.at(25, 25), 'l');
    u.move(25, 25);
    CHECK(is(u.log.last.pos, 10, 10));
}

// ---- roots ----

TEST(roots_are_ordered_by_z_then_as_added) {
    Ui u;
    Control &a = u.make('a', nullptr, 0, 0, 100, 100);
    Control &b = u.make('b', nullptr, 0, 0, 100, 100);
    CHECK(u.router.add_root(a) && u.router.add_root(b));
    CHECK_EQ(u.at(10, 10), 'b');
    CHECK(u.router.add_root(a));            // again: on top
    CHECK_EQ(u.at(10, 10), 'a');
    CHECK_EQ(u.router.roots(0).size(), 3);
    u.root.set_z(1);
    CHECK_EQ(u.at(10, 10), 'r');
    CHECK(u.router.remove_root(u.root) && !u.router.remove_root(u.root));
    CHECK(!u.router.shows(u.leaf));
    CHECK(u.tree.destroy(a));
    CHECK_EQ(u.at(10, 10), 'b');
    CHECK(!u.router.add_root(u.leaf));      // it has a parent
    Tree other;
    CHECK(!u.router.add_root(other.create()));
}

TEST(roots_of_each_window_are_apart) {
    Ui u;
    Control &tool = u.make('t', nullptr, 0, 0, 100, 100);
    CHECK(u.router.add_root(tool, 7));
    u.move(40, 40);
    CHECK(same(u.took(), "l:enter"));
    Event e = Ui::event(EventType::pointer_enter, 40, 40);
    e.window = 7;
    u.router.handle(e);
    CHECK(same(u.took(), "l:exit t:enter"));
    CHECK_EQ(u.log.last.window, 7);
    u.router.handle(Ui::event(EventType::pointer_leave, 0, 0));   // of window 0, late
    CHECK(u.router.hovered() == &tool);
    u.router.forget_window(7);
    CHECK(same(u.took(), "t:exit"));
    CHECK(!u.router.shows(tool));
}

TEST(a_modal_root_takes_all_the_input_of_its_window) {
    Ui u;
    Control &dialog = u.make('d', nullptr, 300, 200, 50, 50);
    dialog.set_modal(true);
    CHECK(u.router.add_root(dialog));
    CHECK(u.down(40, 40));                  // the UI's, but no control's
    CHECK(u.up(40, 40));
    Event w = Ui::event(EventType::wheel, 40, 40);
    CHECK(u.router.handle(w));
    CHECK(same(u.took(), ""));
    dialog.set_visible(false);
    CHECK(u.down(40, 40));
    CHECK(same(u.took(), "l:enter r:down/c m:down/c l:down m:down/b r:down/b"));
    CHECK(!u.down(350, 40, 5));              // nothing there, and no modal root
    CHECK(!u.up(350, 40, 5));
}

// ---- phases ----

TEST(a_press_goes_down_in_capture_then_up_in_bubble) {
    Ui u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (&c == &u.mid && e.phase == Phase::bubble) CHECK(is(e.pos, 20, 20));
        return false;
    };
    CHECK(u.down(40, 40));
    CHECK(same(u.took(), "l:enter r:down/c m:down/c l:down m:down/b r:down/b"));
    CHECK(u.up(40, 40));
    CHECK(same(u.took(), "r:up/c m:up/c l:up m:up/b r:up/b r:click/c m:click/c l:click m:click/b r:click/b"));
}

TEST(true_stops_the_event_in_any_phase) {
    Ui u;
    u.move(40, 40);
    u.took();
    Phase phase = Phase::capture;
    u.log.on = [&](Control &c, const ControlEvent &e) { return &c == &u.mid && e.phase == phase; };
    CHECK(u.down(40, 40));
    CHECK(same(u.took(), "r:down/c m:down/c"));
    phase = Phase::bubble;
    CHECK(u.up(40, 40));
    CHECK(same(u.took(), "r:up/c m:up/c l:up m:up/b r:click/c m:click/c l:click m:click/b"));
}

TEST(a_wheel_goes_to_the_control_under_it) {
    Ui u;
    Event w = Ui::event(EventType::wheel, 40, 45);
    w.delta = {0, -2};
    w.mods = mod_ctrl;
    u.log.on = [](Control &, const ControlEvent &e) { return e.phase == Phase::target; };
    CHECK(u.router.handle(w));
    CHECK(same(u.took(), "r:wheel/c m:wheel/c l:wheel"));
    CHECK(is(u.log.last.delta, 0, -2) && is(u.log.last.pos, 10, 15) && u.log.last.mods == mod_ctrl);
    w.pos = {390, 290};
    CHECK(!u.router.handle(w));
}

// ---- hover ----

TEST(enter_and_exit_do_not_propagate) {
    Ui u;
    u.router.update(0);                      // no pointer yet: nothing is hovered
    CHECK(same(u.took(), ""));
    CHECK(!u.move(40, 40));
    CHECK(u.router.is_hovered(u.leaf) && !u.router.is_hovered(u.mid));
    u.move(250, 250);
    CHECK(same(u.took(), "l:enter l:exit r:enter"));
    u.router.handle(Ui::event(EventType::pointer_leave, 0, 0));
    u.router.update(0);
    CHECK(same(u.took(), "r:exit"));
}

TEST(update_sees_controls_move_under_a_resting_pointer) {
    Ui u;
    u.move(40, 40);
    u.took();
    u.leaf.set_position(vec2(100, 100));
    u.router.update(0);
    CHECK(same(u.took(), "l:exit m:enter"));
    u.tree.destroy(u.mid);
    u.router.update(0);
    CHECK(same(u.took(), "r:enter"));       // no exit for one that is gone
}

TEST(a_disabled_control_hears_only_what_ends) {
    Ui u;
    u.down(40, 40);
    u.took();
    u.leaf.set_disabled(true);
    u.router.update(0);                      // it loses the press
    CHECK(same(u.took(), "l:cancel"));
    CHECK(u.up(40, 40));                    // still the UI's
    CHECK(same(u.took(), ""));
    CHECK(u.down(40, 40));                  // it hides what is behind; the parents still hear
    CHECK(same(u.took(), "r:down/c m:down/c m:down/b r:down/b"));
    u.up(40, 40);
    u.took();
    u.move(250, 250);
    CHECK(same(u.took(), "l:exit r:enter"));
}

// ---- presses ----

TEST(a_drag_and_the_release_come_to_the_control_pressed) {
    Ui u;
    u.down(40, 40);
    u.took();
    u.log.on = [](Control &, const ControlEvent &e) { return e.phase == Phase::target; };
    CHECK(u.move(40, 40));                  // it did not move
    CHECK(same(u.took(), ""));
    CHECK(u.move(350, 40));
    CHECK(same(u.took(), "r:drag/c m:drag/c l:drag l:exit"));
    CHECK(u.router.is_held(u.leaf) && !u.router.hovered());
    CHECK(u.up(350, 40));                   // elsewhere: no click
    CHECK(same(u.took(), "r:up/c m:up/c l:up"));
    CHECK(!u.router.is_held(u.leaf));
    CHECK(!u.move(360, 40));
}

TEST(buttons_are_held_apart) {
    Ui u;
    u.down(40, 40);
    u.down(150, 150, 0, PointerButton::right);
    CHECK(u.router.holder(0, PointerButton::left) == &u.leaf);
    CHECK(u.router.holder(0, PointerButton::right) == &u.mid);
    u.took();
    u.up(150, 150, 0, PointerButton::right);
    CHECK_EQ(int(u.log.last.button), int(PointerButton::right));
    CHECK(u.router.is_held(u.leaf) && !u.router.is_held(u.mid));
    CHECK(!u.up(150, 150, 0, PointerButton::right));
}

TEST(capture_takes_the_drag_and_the_release) {
    Ui u;
    CHECK(!u.router.capture(u.mid));        // no button is down
    u.down(40, 40);
    u.took();
    CHECK(u.router.capture(u.mid));
    CHECK(same(u.took(), "l:cancel"));
    CHECK(u.router.is_held(u.mid) && !u.router.is_held(u.leaf));
    u.move(42, 41);
    CHECK(same(u.took(), "r:drag/c m:drag r:drag/b"));
    u.up(42, 41);
    CHECK(same(u.took(), "r:up/c m:up r:up/b"));
    // Taken by the control under the pointer itself: still no click.
    u.down(100, 100);
    CHECK(u.router.capture(u.leaf) && u.router.capture(u.mid));
    u.took();
    u.up(100, 100);
    CHECK(same(u.took(), "r:up/c m:up r:up/b"));
}

TEST(release_lets_go_but_the_release_stays_the_uis) {
    Ui u;
    u.down(40, 40);
    u.router.release(u.leaf);
    CHECK(!u.router.is_held(u.leaf));
    u.took();
    CHECK(u.move(41, 41));
    CHECK(u.up(41, 41));
    CHECK(same(u.took(), ""));
}

TEST(a_hidden_holder_loses_the_press) {
    Ui u;
    u.down(40, 40);
    u.took();
    u.mid.set_visible(false);
    u.move(45, 40);
    CHECK(same(u.took(), "l:cancel l:exit r:enter"));
}

TEST(losing_the_window_focus_or_the_pointer_cancels) {
    Ui u;
    u.down(40, 40);
    u.took();
    u.router.handle(Ui::event(EventType::window_blur, 0, 0));
    CHECK(same(u.took(), "l:cancel"));
    CHECK(!u.up(40, 40));                   // not the UI's any more
    CHECK(same(u.took(), ""));
    u.down(40, 40);
    u.took();
    CHECK(u.router.handle(Ui::event(EventType::pointer_cancel, 40, 40)));
    CHECK(same(u.took(), "l:cancel"));
    u.down(40, 40);                         // a second press without a release between
    u.took();
    u.down(40, 40);
    CHECK(same(u.took(), "l:cancel r:down/c m:down/c l:down m:down/b r:down/b"));
}

// ---- fingers ----

TEST(fingers_press_on_their_own) {
    Ui u;
    CHECK(u.down(40, 40, 1) && u.down(150, 150, 2));
    CHECK(u.router.is_hovered(u.leaf) && u.router.is_hovered(u.mid));
    CHECK(u.router.capture(u.root, 2));
    CHECK(u.router.is_held(u.leaf) && u.router.is_held(u.root) && !u.router.is_held(u.mid));
    u.took();
    CHECK(u.up(40, 40, 1));
    CHECK(same(u.took(), "r:up/c m:up/c l:up m:up/b r:up/b r:click/c m:click/c l:click m:click/b r:click/b l:exit"));
    CHECK(!u.router.is_hovered(u.leaf) && u.router.is_held(u.root));
    CHECK(u.router.handle(Ui::event(EventType::pointer_cancel, 150, 150, 2)));
    CHECK(same(u.took(), "r:cancel m:exit"));
    CHECK(!u.move(350, 40, 3) && !u.up(350, 40, 3));
}

// ---- handlers that change things ----

TEST(handlers_may_destroy_controls) {
    Ui u;
    const ControlId leaf = u.leaf.id();
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (e.kind == ControlEventKind::down && e.phase == Phase::target) CHECK(u.tree.destroy(c));
        return false;
    };
    CHECK(u.down(40, 40));
    CHECK(same(u.took(), "l:enter r:down/c m:down/c l:down m:down/b r:down/b"));
    CHECK(!u.tree.get(leaf) && !u.router.hovered());
    CHECK(u.up(40, 40));                    // the press is still the UI's
    CHECK(same(u.took(), "m:enter"));
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (&c == &u.root && e.kind == ControlEventKind::down) CHECK(u.tree.destroy(c));
        return false;
    };
    CHECK(u.down(40, 40));                  // all of it, in the capture phase
    CHECK_EQ(u.tree.size(), 0);
    CHECK(same(u.took(), "r:down/c"));
    CHECK(u.up(40, 40));
    u.router.update(0);
}

TEST(handlers_may_remove_roots_and_windows) {
    Ui u;
    u.log.on = [&](Control &, const ControlEvent &e) {
        CHECK(!u.router.handle(Ui::event(EventType::pointer_move, 1, 1)));   // not from a handler
        if (e.kind == ControlEventKind::up) u.router.forget_window(0);
        return false;
    };
    u.down(40, 40);
    u.took();
    CHECK(u.up(40, 40));                    // no click: nothing is there any more
    CHECK(same(u.took(), "r:up/c l:exit m:up/c l:up m:up/b r:up/b"));
    CHECK(u.router.roots(0).empty());
}

TEST(a_click_needs_the_control_still_there) {
    Ui u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (e.kind == ControlEventKind::up && e.phase == Phase::target) c.set_position(vec2(120, 120));
        return false;
    };
    u.down(40, 40);
    u.took();
    u.up(40, 40);
    CHECK(same(u.took(), "r:up/c m:up/c l:up m:up/b r:up/b"));
    u.router.update(0);
    CHECK(same(u.took(), "l:exit m:enter"));
}

TEST(resizing_the_window_lays_its_roots_out_again) {
    Ui u;
    u.root.set_anchor(Anchor::full());
    u.router.layout(0);
    CHECK(is(u.root.rect(), 0, 0, 400, 300));
    Event e;
    e.type = EventType::window_resize;
    e.size = {500, 200};
    u.router.handle(e);
    u.router.update(0);
    CHECK(is(u.root.rect(), 0, 0, 500, 200));
}

TEST(a_held_control_that_is_taken_out_gets_cancel) {
    using pointing::Pointing;
    for (int how = 0; how < 3; ++how) {
        Pointing p;
        Control &root = p.make('r', nullptr, 0, 0, 200, 200);
        Control &c = p.make('c', &root, 10, 10, 50, 50);
        p.down(20, 20);
        CHECK(p.router.is_held(c));
        p.took();
        if (how == 0) p.tree.detach(c);
        else p.router.remove_root(root);
        if (how == 2) p.up(20, 20);
        else p.router.update(0.0);
        CHECK(pointing::same(p.took(), "c:cancel"));
        CHECK(!p.router.is_held(c) && !(c.states() & state::held));
        if (how == 0) p.tree.add_child(root, c);
        else p.router.add_root(root);
        p.up(20, 20);
        CHECK(pointing::same(p.took(), ""));
    }
    // Moved to another parent within a frame, it keeps the button.
    Pointing p;
    Control &root = p.make('r', nullptr, 0, 0, 200, 200);
    Control &box = p.make('b', &root, 100, 0, 100, 100);
    Control &c = p.make('c', &root, 10, 10, 50, 50);
    p.down(20, 20);
    p.tree.add_child(box, c);
    p.router.update(0.0);
    CHECK(p.router.is_held(c));
}
