/* Scrolling by the wheel, by drags and by the position bars. */
#include "finlet/scroll.hpp"
#include "pointing.hpp"

using namespace pointing;

namespace {

/* Scrolls whose events are logged too. */
struct Scrolls : ScrollDelegate {
    Log *log = nullptr;
    float step = 40;
    ScrollStyle style(Control &) override { return {step, 10}; }
    bool event(Control &c, const ControlEvent &e) override {
        const bool mine = ScrollDelegate::event(c, e);
        return log->event(c, e) || mine;
    }
};

/* s (0, 0) 100 x 100, its contents (a column) 400 high; b, a button at their top, 40 high. */
struct Ui : Pointing {
    Scrolls scrolls;
    Control &root = make('r', nullptr, 0, 0, 400, 300);
    Control &scroll = make_scroll('s', &root, 0, 0, 100, 100);
    Control &box = tall('x', &scroll, 80, 400);
    Control &button = make('b', &box, 0, 0, 60, 40);

    ~Ui() { tree.destroy(root); }   // before the delegate that its controls use

    Control &make_scroll(char name, Control *parent, float x, float y, float w, float h) {
        scrolls.log = &log;
        return make(name, parent, x, y, w, h, LayoutKind::scroll, &scrolls);
    }
    Control &tall(char name, Control *parent, float w, float h) {
        Control &c = make(name, parent, 0, 0, 0, 0);
        c.set_min_size(vec2(w, h));
        return c;
    }
    float y() const { return static_cast<float>(scroll.scroll_offset().y); }
    float x() const { return static_cast<float>(scroll.scroll_offset().x); }
};

/* o, 200 x 200 with contents 600 high, around i, 100 x 100 with contents 300 high. */
struct Nested : Ui {
    Control &outer = make_scroll('o', &root, 200, 0, 200, 200);
    Control &outer_box = tall('y', &outer, 180, 600);
    Control &inner = make_scroll('i', &outer_box, 0, 0, 100, 100);
    Control &inner_box = tall('z', &inner, 80, 300);
    static float at(const Control &c) { return static_cast<float>(c.scroll_offset().y); }
};

}  // namespace

TEST(scroll_by_the_wheel) {
    Ui u;
    CHECK(u.wheel(20, 20, 0, -1));
    CHECK_NEAR(u.y(), 40, 0);
    CHECK(u.wheel(20, 20, 0, 0.5f));
    CHECK_NEAR(u.y(), 20, 0);
    CHECK(u.wheel(20, 20, 0, 3));
    CHECK_NEAR(u.y(), 0, 0);
    u.took();
    u.wheel(20, 20, 0, 1);                           // at its edge, it still keeps the wheel
    CHECK(u.took().find("r:wheel/b") == std::string::npos);
    u.wheel(20, 20, 1, 0);                           // it does not scroll sideways
    CHECK(u.took().find("r:wheel/b") != std::string::npos);
    u.wheel(20, 20, 0, NAN);
    CHECK(u.y() == 0);
    u.wheel(20, 20, 0, -INFINITY);
    CHECK_NEAR(u.y(), 300, 0);
}

TEST(scroll_sideways_by_the_wheel) {
    Ui u;
    u.box.set_min_size(vec2(400, 400));
    u.scroll.set_scroll_axes(true, true);
    u.wheel(20, 20, 1, -2);
    CHECK(is(u.scroll.scroll_offset(), 40, 80));
    u.wheel(20, 20, 0, -1, mod_shift);
    CHECK(is(u.scroll.scroll_offset(), 80, 80));
    u.scroll.set_scroll_axes(true, false);
    u.router.layout(0);
    u.wheel(20, 20, 0, 1);
    CHECK_NEAR(u.x(), 40, 0);
}

TEST(scroll_by_a_drag_on_itself) {
    Ui u;
    u.box.set_takes_pointer(false);
    u.down(80, 80);
    CHECK(u.router.holder(0, PointerButton::left) == &u.scroll);
    u.move(80, 78);                                  // from the first pixel
    CHECK_NEAR(u.y(), 2, 0);
    u.move(80, 30);
    CHECK_NEAR(u.y(), 50, 0);
    u.move(80, 200);
    CHECK_NEAR(u.y(), 0, 0);
    u.move(80, 60);
    u.down(80, 60, 0, PointerButton::right);         // another button does not end it
    u.up(80, 60, 0, PointerButton::right);
    u.move(80, 50);
    CHECK_NEAR(u.y(), 30, 0);
    u.up(80, 50);
    u.move(80, 10);
    CHECK_NEAR(u.y(), 30, 0);
}

TEST(scroll_by_a_drag_on_a_button_that_is_then_not_pressed) {
    Ui u;
    u.down(20, 30);
    u.move(20, 26);
    CHECK_NEAR(u.y(), 0, 0);                         // it may still be a click
    u.took();
    u.move(20, 10);
    CHECK_NEAR(u.y(), 20, 0);                        // from the press: nothing is lost
    CHECK(u.took().find("b:cancel") != std::string::npos);
    u.up(20, 10);
    CHECK(u.took().find("click") == std::string::npos);
}

TEST(scroll_not_by_a_drag_across_it) {
    Ui u;
    u.down(20, 30);
    u.move(50, 28);
    CHECK(u.router.holder(0, PointerButton::left) == &u.button);
    u.move(50, 10);                                  // decided once
    CHECK_NEAR(u.y(), 0, 0);
}

TEST(scroll_leaves_a_slider_the_mouse_but_not_a_finger) {
    Ui u;
    u.log.on = [&](Control &c, const ControlEvent &e) {
        return &c == &u.button && e.kind == ControlEventKind::drag_start;
    };
    u.down(20, 30);
    u.move(20, 10);
    u.up(20, 10);
    CHECK_NEAR(u.y(), 0, 0);
    u.down(20, 30, 5);
    u.move(20, 10, 5);
    CHECK_NEAR(u.y(), 20, 0);
    u.up(20, 10, 5);
    u.scroll.scroll_to(vec2(0, 0));
    u.down(20, 30, 6);
    u.move(50, 30, 6);                               // sideways: the slider's
    CHECK(u.router.holder(6, PointerButton::left) == &u.button);
}

TEST(scroll_follows_the_pointer_when_scaled) {
    Ui u;
    u.scroll.set_pivot(vec2(0, 0));
    u.scroll.set_scale(2);
    u.box.set_takes_pointer(false);
    u.button.set_visible(false);
    u.down(100, 100);
    u.move(100, 60);
    CHECK_NEAR(u.y(), 20, 0);
}

TEST(scroll_the_innermost_that_can_move_takes_the_drag) {
    for (std::uint64_t pointer : {0, 5}) {
        Nested u;
        const auto drag = [&](float from, float to) {
            u.down(220, from, pointer);
            u.move(220, to, pointer);
            u.up(220, to, pointer);
        };
        drag(80, 50);
        CHECK_NEAR(u.at(u.inner), 30, 0);
        CHECK_NEAR(u.at(u.outer), 0, 0);
        u.inner.scroll_to(vec2(0, 200));             // at its end
        drag(80, 50);
        CHECK_NEAR(u.at(u.inner), 200, 0);
        CHECK_NEAR(u.at(u.outer), 30, 0);
        drag(20, 40);
        CHECK_NEAR(u.at(u.inner), 180, 0);
        u.inner.scroll_to(vec2(0, 0));
        u.outer.scroll_to(vec2(0, 0));
        u.down(220, 20, pointer);                    // both at the start: the outermost
        u.move(220, 40, pointer);
        CHECK(u.router.holder(pointer, PointerButton::left) == &u.outer);
        u.move(220, 10, pointer);
        CHECK_NEAR(u.at(u.outer), 10, 0);
    }
}

TEST(scroll_an_inner_one_with_nothing_to_move) {
    for (std::uint64_t pointer : {0, 5}) {
        Nested u;
        u.inner_box.set_min_size(vec2(80, 50));
        u.inner_box.set_takes_pointer(false);
        u.down(220, 80, pointer);
        CHECK(u.router.holder(pointer, PointerButton::left) == &u.inner);
        u.move(220, 50, pointer);
        CHECK_NEAR(u.at(u.outer), 30, 0);
        CHECK(u.wheel(220, 50, 0, -1));
        CHECK(u.at(u.outer) > 30);                   // nor does it keep the wheel
    }
}

TEST(scroll_bars_are_beside_the_view) {
    Ui u;
    u.scroll.set_gutter(12);
    u.scroll.set_scroll_axes(true, true);
    u.box.set_min_size(vec2(176, 400));
    u.router.layout(0);                              // the view is 88 x 88
    const auto y = u.scrolls.bar(u.scroll, Direction::column), x = u.scrolls.bar(u.scroll, Direction::row);
    CHECK(y && x);
    CHECK(is(y->track, 90, 0, 10, 88) && is(x->track, 0, 90, 88, 10));
    CHECK(is(y->thumb, 90, 0, 10, 20));              // at least twice its width
    CHECK(is(x->thumb, 0, 90, 44, 10));
    u.scroll.scroll_to(vec2(88, 312));
    CHECK(is(u.scrolls.bar(u.scroll, Direction::column)->thumb, 90, 68, 10, 20));
    CHECK(is(u.scrolls.bar(u.scroll, Direction::row)->thumb, 44, 90, 44, 10));
    CHECK(u.scrolls.bar_at(u.scroll, vec2(95, 50)) == Direction::column);
    CHECK(u.scrolls.bar_at(u.scroll, vec2(50, 95)) == Direction::row);
    CHECK(!u.scrolls.bar_at(u.scroll, vec2(50, 50)) && !u.scrolls.bar_at(u.scroll, vec2(95, 95)));
    u.box.set_min_size(vec2(10, 10));
    u.router.layout(0);
    CHECK(!u.scrolls.bar(u.scroll, Direction::column) && !u.scrolls.bar_at(u.scroll, vec2(95, 50)));
}

TEST(scroll_by_the_thumb) {
    Ui u;
    u.scroll.set_gutter(10);                         // thumb 25 of 100: 75 of travel for 300
    u.down(95, 10);
    CHECK(u.scrolls.dragged_bar(u.scroll) == Direction::column);
    u.move(95, 25);
    CHECK_NEAR(u.y(), 60, 0.001);
    u.move(20, 85);                                  // off the bar
    CHECK_NEAR(u.y(), 300, 0.001);
    u.up(20, 85);
    CHECK(!u.scrolls.dragged_bar(u.scroll));
    u.down(95, 90);
    CHECK(u.scrolls.dragged_bar(u.scroll));
    u.router.handle(u.event(EventType::window_blur, 0, 0, 0));
    CHECK(!u.scrolls.dragged_bar(u.scroll));
}

TEST(scroll_a_page_by_the_track) {
    Ui u;
    u.scroll.set_gutter(10);
    CHECK(u.down(95, 90));
    CHECK_NEAR(u.scrolls.page(u.scroll, Direction::column), 75, 0);
    CHECK_NEAR(u.y(), 75, 0);
    CHECK(!u.scrolls.dragged_bar(u.scroll));
    u.move(95, 60);
    CHECK_NEAR(u.y(), 75, 0);
    u.up(95, 60);
    u.down(95, 1);
    CHECK_NEAR(u.y(), 0, 0);
}

TEST(scroll_a_bar_keeps_its_drag) {
    for (std::uint64_t pointer : {0, 5}) {
        Nested u;
        u.inner.set_gutter(10);
        u.down(295, 10, pointer);                    // the inner thumb, at its start
        u.move(295, 90, pointer);
        CHECK(u.at(u.inner) > 0);
        u.move(295, 10, pointer);
        u.up(295, 10, pointer);
        u.down(295, 10, pointer);
        u.outer.scroll_to(vec2(0, 5));
        u.move(295, 0, pointer);
        u.move(295, -20, pointer);                   // it cannot move that way, and is not taken
        CHECK(u.router.holder(pointer, PointerButton::left) == &u.inner);
        CHECK_NEAR(u.at(u.outer), 5, 0);
    }
}

TEST(scroll_two_fingers_two_scrolls) {
    Nested u;
    u.down(20, 80, 5);
    u.down(220, 80, 6);
    u.move(20, 60, 5);
    u.move(220, 50, 6);
    CHECK_NEAR(u.y(), 20, 0);
    CHECK_NEAR(u.at(u.inner), 30, 0);
    CHECK(u.tree.destroy(u.scroll));
    u.move(20, 10, 5);
    u.move(220, 40, 6);
    CHECK_NEAR(u.at(u.inner), 40, 0);
}

TEST(scroll_disabled_does_not_move) {
    Nested u;
    u.inner.set_disabled(true);
    u.wheel(220, 50, 0, -1);
    CHECK_NEAR(u.at(u.inner), 0, 0);
    CHECK_NEAR(u.at(u.outer), 40, 0);
    u.down(220, 50, 5);
    u.move(220, 30, 5);
    CHECK_NEAR(u.at(u.inner), 0, 0);
    CHECK_NEAR(u.at(u.outer), 60, 0);
}
