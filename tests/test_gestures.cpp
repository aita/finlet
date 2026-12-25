/* Gestures: who takes a drag, click counts, long presses, drag and drop. */
#include "pointing.hpp"

using namespace pointing;

namespace {

/* root r (0, 0) 300 x 300 > m (20, 20) 200 x 200 > l (30, 30) in the window, 50 x 50. */
struct Ui : Pointing {
    Control &root = make('r', nullptr, 0, 0, 300, 300);
    Control &mid = make('m', &root, 20, 20, 200, 200);
    Control &leaf = make('l', &mid, 10, 10, 50, 50);

    /* `name` handles the kind, in the phase. */
    void takes(char name, ControlEventKind kind, Phase phase = Phase::target) {
        log.on = [=](Control &c, const ControlEvent &e) {
            return Log::name(c) == name && e.kind == kind && e.phase == phase;
        };
    }
};

/* Drag and drop: s (10, 10), a (100, 10) > b (110, 20), and c (200, 10), under r. */
struct Drops : Pointing {
    Control &root = make('r', nullptr, 0, 0, 300, 100);
    Control &source = make('s', &root, 10, 10, 50, 50);
    Control &outer = make('a', &root, 100, 10, 80, 80);
    Control &inner = make('b', &outer, 10, 10, 30, 30);
    Control &other = make('c', &root, 200, 10, 50, 50);
    char accepts = 'a';
    bool took_it = true;

    Drops() {
        log.on = [this](Control &c, const ControlEvent &e) { return handle(c, e); };
    }
    bool handle(Control &c, const ControlEvent &e) {
        switch (e.kind) {
        case ControlEventKind::drag_start:
            if (&c == &source) return router.start_drag(c, 7, e.pointer);
            return false;
        case ControlEventKind::drag_over: return Log::name(c) == accepts && e.phase != Phase::capture;
        case ControlEventKind::drop: return took_it;
        default: return false;
        }
    }
    void start() {
        down(20, 20);
        move(30, 20);
        CHECK(router.dragging(source));
        took();
    }
    /* Only the drag and drop events that go to their control alone. */
    std::string alone() {
        const std::string all = took();
        std::string out;
        std::size_t i = 0;
        while (i < all.size()) {
            const std::size_t end = std::min(all.find(' ', i), all.size());
            const std::string word = all.substr(i, end - i);
            if (word.find('+') != word.npos || word.find(":drop") != word.npos || word.find(":end") != word.npos)
                out += (out.empty() ? "" : " ") + word;
            i = end + 1;
        }
        return out;
    }
};

}  // namespace

// ---- who takes a drag ----

TEST(drag_start_comes_once_past_the_threshold) {
    Ui u;
    u.down(40, 40);
    u.took();
    u.move(43, 40);
    CHECK(same(u.took(), "r:drag/c m:drag/c l:drag m:drag/b r:drag/b"));
    u.takes('l', ControlEventKind::drag_start);
    u.move(43, 44);                                  // 5 away
    CHECK(same(u.took(), "r:start/c m:start/c l:start r:drag/c m:drag/c l:drag m:drag/b r:drag/b"));
    CHECK(is(u.log.last.start, 40, 40) && is(u.log.last.pos, 43, 44));   // (the last one is the root's)
    CHECK(u.log.last.target == u.leaf.id());
    u.move(60, 60);
    CHECK(same(u.took(), "r:drag/c m:drag/c l:drag m:drag/b r:drag/b"));
    u.up(60, 60);
    CHECK(same(u.took(), "r:up/c m:up/c l:up m:up/b r:up/b r:click/c m:click/c l:click m:click/b r:click/b"));
}

TEST(drag_start_needs_more_from_a_finger) {
    Ui u;
    u.down(40, 40, 5);
    u.move(49, 40, 5);
    CHECK(u.took().find("start") == std::string::npos);
    u.move(50, 40, 5);
    CHECK(u.took().find("l:start") != std::string::npos);
    Gestures g;
    g.drag_distance = 20;
    u.router.set_gestures(g);
    u.down(40, 40);
    u.move(59, 40);
    CHECK(u.took().find("start") == std::string::npos);
    u.move(60, 40);
    CHECK(u.took().find("l:start") != std::string::npos);
}

TEST(drag_start_positions_are_in_each_controls_space) {
    Ui u;
    u.mid.set_pivot(vec2(0, 0));
    u.mid.set_scale(2);                              // l is at (40, 40), 100 x 100
    u.takes('l', ControlEventKind::drag_start);
    u.down(60, 60);
    u.move(80, 60);
    u.log.on = [](Control &, const ControlEvent &e) { return e.phase == Phase::target; };
    u.move(82, 60);
    CHECK(is(u.log.last.start, 10, 10) && is(u.log.last.pos, 21, 10));
}

TEST(drag_an_ancestor_takes_it_in_its_capture_phase) {
    Ui u;
    u.takes('m', ControlEventKind::drag_start, Phase::capture);
    u.down(40, 40);
    u.took();
    u.move(50, 40);
    CHECK(same(u.took(), "r:start/c m:start/c l:cancel r:drag/c m:drag r:drag/b"));
    CHECK(u.router.holder(0, PointerButton::left) == &u.mid);
    u.up(100, 100);                                  // over m itself: still no click
    CHECK(same(u.took(), "r:drag/c m:drag r:drag/b r:up/c m:up r:up/b"));
}

TEST(drag_an_ancestor_takes_one_the_target_did_not_want) {
    Ui u;
    u.takes('m', ControlEventKind::drag_start, Phase::bubble);
    u.down(40, 40);
    u.took();
    u.move(50, 40);
    CHECK(same(u.took(), "r:start/c m:start/c l:start m:start/b l:cancel r:drag/c m:drag r:drag/b"));
}

TEST(drag_a_capture_in_drag_start_wins_over_the_handler) {
    Ui u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (e.kind != ControlEventKind::drag_start || Log::name(c) != 'm') return false;
        u.router.capture(u.root);
        return true;
    };
    u.down(40, 40);
    u.move(50, 40);
    CHECK(u.router.holder(0, PointerButton::left) == &u.root);
}

TEST(drag_the_controls_may_go_in_drag_start) {
    for (char who : {'l', 'm', 'r'}) {
        Ui u;
        u.log.on = [&](Control &c, const ControlEvent &e) {
            if (e.kind != ControlEventKind::drag_start || Log::name(c) != 'm') return false;
            Control &gone = who == 'l' ? u.leaf : who == 'm' ? u.mid : u.root;
            return u.tree.destroy(gone);
        };
        u.down(40, 40);
        u.move(50, 40);
        CHECK(u.up(50, 40));
        u.log.on = nullptr;
        CHECK(!u.move(51, 40));
    }
}

TEST(drag_each_button_has_its_own) {
    Ui u;
    u.down(40, 40);
    u.move(46, 40);
    u.down(46, 40, 0, PointerButton::right);
    u.took();
    u.takes('r', ControlEventKind::drag_start, Phase::capture);
    u.move(52, 40);
    CHECK(u.router.holder(0, PointerButton::left) == &u.leaf);
    CHECK(u.router.holder(0, PointerButton::right) == &u.root);
}

// ---- clicks ----

TEST(clicks_count_a_quick_series_on_one_control) {
    Ui u;
    const auto click = [&](double t, float x, PointerButton b = PointerButton::left) {
        u.now = t;
        u.down(x, 40, 0, b);
        const std::uint32_t at_down = u.log.last.clicks;
        u.up(x, 40, 0, b);
        CHECK_EQ(u.log.last.clicks, at_down);
        CHECK(u.log.last.kind == ControlEventKind::click);
        return at_down;
    };
    CHECK_EQ(click(1.0, 40), 1);
    CHECK_EQ(click(1.3, 43), 2);
    CHECK_EQ(click(1.6, 43), 3);
    CHECK_EQ(click(2.1, 43), 1);                     // too late
    CHECK_EQ(click(2.2, 48), 1);                     // too far
    CHECK_EQ(click(2.3, 48, PointerButton::right), 1);
    CHECK_EQ(click(2.4, 48), 1);
    CHECK_EQ(click(2.5, 100), 1);                    // another control
    CHECK_EQ(click(2.6, 100), 2);
    u.router.handle(u.event(EventType::window_blur, 0, 0, 0));
    CHECK_EQ(click(2.7, 100), 1);
}

TEST(clicks_of_a_finger_may_be_further_apart) {
    Ui u;
    u.down(40, 40, 5);                               // (each tap is a pointer of its own)
    u.up(40, 40, 5);
    u.now = 0.2;
    u.down(55, 50, 6);
    CHECK_EQ(u.log.last.clicks, 2);
    u.up(55, 50, 6);
    u.down(55, 50);                                  // the mouse begins its own
    CHECK_EQ(u.log.last.clicks, 1);
}

// ---- long press ----

TEST(long_press_of_a_finger_that_rests) {
    Ui u;
    u.takes('m', ControlEventKind::long_press, Phase::bubble);
    CHECK(!u.router.next_update());
    u.now = 10;
    u.down(40, 40, 5);
    CHECK(u.router.next_update() && *u.router.next_update() == 10.5);
    u.now = 10.2;
    u.move(44, 40, 5);                               // it wobbles
    u.took();
    u.router.update(10.4);
    CHECK(same(u.took(), ""));
    u.router.update(10.5);
    CHECK(same(u.took(), "r:long/c m:long/c l:long m:long/b"));
    CHECK(is(u.log.last.pos, 20, 20) && u.log.last.time == 10.5);
    CHECK(!u.router.next_update());
    u.router.update(11);
    CHECK(same(u.took(), ""));
    u.up(44, 40, 5);
    CHECK(same(u.took(), "r:up/c m:up/c l:up m:up/b r:up/b"));   // handled: no click
}

TEST(long_press_nobody_wants_leaves_the_click) {
    Ui u;
    u.down(40, 40, 5);
    u.router.update(1);
    u.took();
    u.up(40, 40, 5);
    CHECK(u.took().find("l:click") != std::string::npos);
}

TEST(long_press_is_not_the_mouses_nor_a_drags) {
    Ui u;
    u.down(40, 40);
    u.down(40, 40, 5);
    u.move(60, 40, 5);
    u.took();
    CHECK(!u.router.next_update());
    u.router.update(5);
    CHECK(same(u.took(), ""));
}

TEST(long_press_may_destroy_the_control) {
    Ui u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        return e.kind == ControlEventKind::long_press && &c == &u.leaf && u.tree.destroy(u.mid);
    };
    u.down(40, 40, 5);
    u.router.update(1);
    CHECK(!u.router.next_update());
    CHECK(u.up(40, 40, 5));
}

// ---- drag and drop ----

TEST(drop_a_payload_on_a_target_that_accepts_it) {
    Drops u;
    u.start();
    u.move(120, 30);                                 // over b, in a, which accepts
    CHECK(same(u.took(), "r:drag/c s:drag r:drag/b s:leave+ a:enter+ b:enter+ "
                         "r:over/c a:over/c b:over a:over/b"));
    CHECK(u.log.last.payload == 7 && u.log.last.source == u.source.id());
    CHECK(is(u.log.last.pos, 20, 20));
    const Vector<CarriedDrag> all = u.router.drags();
    CHECK(all.size() == 1 && all[0].source == u.source.id() && all[0].payload == 7);
    CHECK(all[0].target == u.outer.id() && is(all[0].pos, 120, 30));
    u.move(121, 30);
    CHECK(same(u.alone(), ""));                      // still over the same ones
    bool accepted = false;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (e.kind == ControlEventKind::drag_end) accepted = e.accepted;
        return u.handle(c, e);
    };
    u.up(121, 30);
    CHECK(same(u.took(), "r:over/c a:over/c b:over a:over/b a:drop b:leave+ a:leave+ r:leave+ s:end "
                         "r:up/c s:up r:up/b"));
    CHECK(accepted);
    CHECK(!u.router.dragging(u.source) && u.router.drags().empty());
}

TEST(drop_a_control_that_refuses_still_hears) {
    Drops u;
    u.accepts = '-';
    u.start();
    u.move(120, 30);
    u.move(210, 30);
    CHECK(same(u.alone(), "s:leave+ a:enter+ b:enter+ b:leave+ a:leave+ c:enter+"));
    u.up(210, 30);
    CHECK(same(u.alone(), "c:leave+ r:leave+ s:end"));
}

TEST(drop_the_target_may_not_take_it) {
    Drops u;
    u.took_it = false;
    bool accepted = true;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (e.kind == ControlEventKind::drag_end) accepted = e.accepted;
        return u.handle(c, e);
    };
    u.start();
    u.up(150, 80);
    CHECK(same(u.alone(), "s:leave+ a:enter+ a:drop a:leave+ r:leave+ s:end"));
    CHECK(!accepted);
}

TEST(drop_cancelled) {
    Drops u;
    u.start();
    u.move(150, 80);
    u.took();
    CHECK(u.router.cancel_drag());
    CHECK(same(u.took(), "a:leave+ r:leave+ s:end"));
    CHECK(!u.router.cancel_drag());
    u.up(150, 80);                                   // the press goes on, without a click
    CHECK(same(u.took(), "r:up/c s:up r:up/b"));

    u.start();
    u.router.handle(u.event(EventType::window_blur, 0, 0, 0));
    CHECK(same(u.took(), "s:leave+ r:leave+ s:end s:cancel"));
    CHECK(u.router.drags().empty());
}

TEST(drop_needs_a_held_button) {
    Drops u;
    CHECK(!u.router.start_drag(u.source, 1));
    u.move(20, 20);
    CHECK(!u.router.start_drag(u.source, 1));
    u.down(20, 20);
    CHECK(!u.router.start_drag(u.other, 1));
    CHECK(!u.router.start_drag(u.root, 1));          // an ancestor: only in a gesture
    CHECK(u.router.start_drag(u.source, 1));         // before any move
    CHECK(!u.router.start_drag(u.source, 2));
    u.took();
    u.router.update(0);
    CHECK(same(u.alone(), "r:enter+ s:enter+"));
    u.move(60, 60);
    CHECK(u.took().find("start") == std::string::npos);   // the drag is taken
    u.up(60, 60);
    u.source.set_disabled(true);
    u.down(20, 20);
    CHECK(!u.router.start_drag(u.source, 1));
}

TEST(drop_an_ancestor_starts_it) {
    Drops u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (e.kind == ControlEventKind::drag_start && &c == &u.outer && e.phase == Phase::bubble)
            return u.router.start_drag(c, 9);
        return false;
    };
    u.down(120, 30);
    u.took();
    u.move(130, 30);
    CHECK(u.router.dragging(u.outer) && u.router.holder(0, PointerButton::left) == &u.outer);
    CHECK(same(u.took(), "r:start/c a:start/c b:start a:start/b b:cancel r:drag/c a:drag r:drag/b "
                         "r:enter+ a:enter+ b:enter+ r:over/c a:over/c b:over a:over/b r:over/b"));
}

TEST(drop_starts_from_a_long_press) {
    Drops u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        if (e.kind == ControlEventKind::long_press && &c == &u.source) return u.router.start_drag(c, 1, e.pointer);
        return Log::name(c) == 'r' && e.kind == ControlEventKind::drag_start;   // like a scroll around it
    };
    u.down(20, 20, 5);
    u.router.update(1);
    CHECK(same(u.alone(), "r:enter+ s:enter+"));
    u.move(120, 30, 5);
    CHECK(u.router.holder(5, PointerButton::left) == &u.source);   // the scroll does not get it
    CHECK(same(u.alone(), "s:leave+ a:enter+ b:enter+"));
    u.up(120, 30, 5);
    CHECK(same(u.alone(), "b:leave+ a:leave+ r:leave+ s:end"));
}

TEST(drop_two_fingers_carry_two) {
    Drops u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        return e.kind == ControlEventKind::drag_start && e.phase == Phase::target &&
               u.router.start_drag(c, e.pointer, e.pointer);
    };
    u.down(20, 20, 5);
    u.down(210, 20, 6);
    u.move(40, 20, 5);
    u.move(230, 20, 6);
    CHECK(u.router.dragging(u.source) && u.router.dragging(u.other));
    u.router.cancel_drag(5);
    CHECK(!u.router.dragging(u.source) && u.router.dragging(u.other));
}

TEST(drop_disabled_controls) {
    Drops u;
    u.start();
    u.move(150, 80);
    u.took();
    u.outer.set_disabled(true);
    u.source.set_disabled(true);                     // both still hear the end
    u.up(150, 80);
    CHECK(same(u.alone(), "a:leave+ r:leave+ s:end"));
}

TEST(drop_the_source_may_hide_and_may_go) {
    Drops u;
    u.start();
    u.source.set_visible(false);
    u.move(150, 80);
    CHECK(u.router.dragging(u.source));              // the drag follows the button
    u.took();
    CHECK(u.up(150, 80));
    CHECK(same(u.alone(), "a:drop a:leave+ r:leave+ s:end"));

    u.source.set_visible(true);
    u.start();
    u.move(150, 80);
    u.took();
    CHECK(u.tree.destroy(u.source));
    u.router.update(0);
    CHECK(same(u.took(), "a:leave+ r:leave+"));
    CHECK(u.router.drags().empty());
}

TEST(drop_looks_again_when_controls_move) {
    Drops u;
    u.start();
    u.move(150, 80);
    u.took();
    u.router.update(0);
    CHECK(same(u.took(), ""));
    u.outer.set_position(vec2(100, 200));
    u.router.update(0);
    CHECK(same(u.alone(), "a:leave+"));
}

TEST(drop_handlers_may_end_it_or_destroy) {
    for (ControlEventKind when : {ControlEventKind::drag_enter, ControlEventKind::drag_over,
                                  ControlEventKind::drag_leave, ControlEventKind::drop}) {
        for (int what = 0; what < 3; ++what) {
            Drops u;
            int depth = 0, enters = 0, leaves = 0;
            u.log.on = [&](Control &c, const ControlEvent &e) {
                enters += e.kind == ControlEventKind::drag_enter;
                leaves += e.kind == ControlEventKind::drag_leave;
                if (e.kind == when && Log::name(c) == 'a' && depth++ == 0) {
                    if (what == 0) u.router.cancel_drag();
                    if (what == 1) u.tree.destroy(u.outer);
                    if (what == 2) u.tree.destroy(u.root);
                    return true;
                }
                return u.handle(c, e);
            };
            u.start();
            u.move(120, 30);
            u.move(250, 80);
            u.move(120, 30);
            u.up(120, 30);
            CHECK(u.router.drags().empty());
            if (what == 0) CHECK_EQ(enters, leaves);
        }
    }
}

TEST(files_from_outside) {
    Drops u;
    char takes = 'a';
    u.log.on = [&](Control &c, const ControlEvent &e) {
        return (e.kind == ControlEventKind::files_over && Log::name(c) == takes && e.phase != Phase::capture) ||
               e.kind == ControlEventKind::files_drop;
    };
    const auto files = [&](EventType type, float x, float y) {
        Event e = u.event(type, x, y, 0);
        if (type == EventType::files_drop) e.text = "/a.png\n/b.png";
        return u.router.handle(e);
    };
    u.took();
    CHECK(files(EventType::files_over, 120, 30));             // b does not want them, a does
    CHECK(u.took() == "r:files/c a:files/c b:files a:files/b");
    CHECK_NEAR(u.log.last.pos.x, 20, 0.001);
    CHECK(!files(EventType::files_over, 210, 20));            // c does not
    CHECK(u.took() == "r:files/c c:files r:files/b a:files-");
    CHECK(!files(EventType::files_leave, 0, 0));
    CHECK(u.took().empty());
    CHECK(files(EventType::files_over, 105, 15));
    u.took();
    CHECK(!files(EventType::files_leave, 0, 0));
    CHECK(u.took() == "a:files-");
    CHECK(files(EventType::files_drop, 105, 15));             // (it is asked at the last moment)
    CHECK(u.took() == "r:files/c a:files a:files! a:files-");
    takes = '-';
    CHECK(!files(EventType::files_drop, 105, 15));
    CHECK(u.took() == "r:files/c a:files r:files/b");
    // A root takes them for its window, but not from behind a modal one.
    takes = 'r';
    CHECK(files(EventType::files_over, 350, 250));
    CHECK(u.took() == "r:files");
    Control &shade = u.make('m', nullptr, 0, 0, 10, 10);
    shade.set_modal(true);
    CHECK(!files(EventType::files_over, 350, 250));
    CHECK(u.took() == "m:files r:files-");
    u.tree.destroy(shade);
    // Its target goes, before and during the drop.
    takes = 'c';
    CHECK(files(EventType::files_over, 210, 20));
    u.log.on = [&](Control &c, const ControlEvent &e) {
        const bool wanted = Log::name(c) == 'c';
        if (e.kind == ControlEventKind::files_drop) u.tree.destroy(c);
        return wanted;
    };
    CHECK(files(EventType::files_drop, 210, 20));
    CHECK(!files(EventType::files_leave, 0, 0));
}
