/* The layout: the box model, anchors, flex, grid, center, scroll and custom
   containers, height for width, and when a layout runs. */
#include <cmath>
#include <limits>

#include "controls.hpp"

using namespace controls;

namespace {

/* A flex row at 0, 0, `width` by 20. */
struct Row : Fixture {
    Control &row;
    explicit Row(float width) : row(make(LayoutKind::flex, nullptr, rect(0, 0, width, 20))) {}
    float x(std::size_t i) const { return float(row.children()[i]->rect().x); }
    float w(std::size_t i) const { return float(row.children()[i]->rect().w); }
};

}  // namespace

// ---- flex: along the line ----

TEST(flex_grow_shares_and_stops_at_the_maximum) {
    Row f(100);
    Control &a = f.fixed(&f.row, 10, 5), &b = f.fixed(&f.row, 10, 5);
    a.set_grow(1);
    a.set_max_size(vec2(30, unlimited));
    b.set_grow(1);
    f.layout(f.row);
    CHECK_EQ(f.w(0), 30);   // 80 free: 40 each, but a stops at 30 and b takes the rest
    CHECK_EQ(f.w(1), 70);
}

TEST(flex_weights_below_one_share_that_fraction) {
    Row f(100);
    f.fixed(&f.row, 0, 5).set_grow(0.25f);
    f.layout(f.row);
    CHECK_EQ(f.w(0), 25);
    Row g(50);
    Control &a = g.fixed(&g.row, 0, 5);
    a.set_basis(100.0f);
    a.set_shrink(0.5f);
    g.layout(g.row);
    CHECK_EQ(g.w(0), 75);   // half of the 50 missing
}

TEST(flex_shrink_by_weight_times_basis_not_below_the_minimum) {
    Row f(80);
    f.fixed(&f.row, 10, 5).set_basis(60.0f);
    Control &b = f.fixed(&f.row, 10, 5);
    b.set_basis(40.0f);
    b.set_shrink(2);
    f.layout(f.row);
    CHECK_NEAR(f.w(0), 51, 1);   // 20 missing: a gives 20 * 60 / 140, b 20 * 80 / 140
    CHECK_EQ(f.w(0) + f.w(1), 80);
    Row g(60);
    g.fixed(&g.row, 30, 5).set_basis(50.0f);   // can give up only 20
    g.fixed(&g.row, 10, 5).set_basis(50.0f);
    g.layout(g.row);
    CHECK_EQ(g.w(0), 30);
    CHECK_EQ(g.w(1), 30);
}

TEST(flex_basis_is_the_starting_size) {
    Row f(200);
    f.fixed(&f.row, 10, 5).set_basis(50.0f);
    f.fixed(&f.row, 10, 5);
    f.layout(f.row);
    CHECK_EQ(f.w(0), 50);
    CHECK_EQ(f.w(1), 10);
}

TEST(flex_justify) {
    const struct {
        Justify how;
        float x[3];
    } cases[] = {
        {Justify::start, {0, 10, 20}},         {Justify::center, {35, 45, 55}},
        {Justify::end, {70, 80, 90}},          {Justify::space_between, {0, 45, 90}},
        {Justify::space_around, {12, 45, 78}}, {Justify::space_evenly, {18, 45, 73}},
    };
    for (const auto &t : cases) {
        Row f(100);
        for (int i = 0; i < 3; ++i) f.fixed(&f.row, 10, 5);
        f.row.set_justify(t.how);
        f.layout(f.row);
        for (std::size_t i = 0; i < 3; ++i) CHECK_EQ(f.x(i), t.x[i]);
        // A line that does not fit starts at the start whatever the mode.
        Row g(100);
        g.fixed(&g.row, 60, 5);
        g.fixed(&g.row, 60, 5);
        g.row.set_justify(t.how);
        g.layout(g.row);
        CHECK(g.x(0) == 0 && g.w(0) == 60 && g.x(1) == 60 && g.w(1) == 60);
    }
}

TEST(flex_edges_are_whole_pixels_and_touch) {
    Row f(100);
    for (int i = 0; i < 3; ++i) f.fixed(&f.row, 0, 5).set_grow(1);
    f.layout(f.row);
    CHECK(f.x(0) == 0 && f.x(1) == 33 && f.x(2) == 67);
    CHECK(f.w(0) == 33 && f.w(1) == 34 && f.w(2) == 33);
}

// ---- flex: across, and columns ----

TEST(flex_align_and_align_self) {
    Row f(100);
    f.row.set_align(Align::center);
    Control &a = f.fixed(&f.row, 10, 6), &b = f.fixed(&f.row, 10, 6), &c = f.fixed(&f.row, 10, 6);
    b.set_align_self(AlignSelf::stretch);
    b.set_max_size(vec2(unlimited, 15));
    c.set_align_self(AlignSelf::end);
    f.layout(f.row);
    CHECK(is(a.rect(), 0, 7, 10, 6));
    CHECK(is(b.rect(), 10, 0, 10, 15));
    CHECK(is(c.rect(), 20, 14, 10, 6));
}

TEST(flex_row_with_gaps_and_a_column) {
    Fixture f;
    Control &row = f.make(LayoutKind::flex, nullptr, rect(0, 0, 200, 40));
    row.set_gap(10);
    Control &a = f.fixed(&row, 30, 10), &b = f.fixed(&row, 20, 20), &c = f.fixed(&row, 20, 10);
    b.set_grow(1);
    c.set_grow(3);
    c.set_align_self(AlignSelf::center);
    f.layout(row);   // free: 200 - 70 - 20 = 110, so b gets 27.5 more and c 82.5
    CHECK(is(a.rect(), 0, 0, 30, 40));
    CHECK(is(b.rect(), 40, 0, 48, 40));
    CHECK(is(c.rect(), 98, 15, 102, 10));

    Control &col = f.make(LayoutKind::flex, nullptr, rect(0, 0, 50, 100));
    col.set_direction(Direction::column);
    col.set_gap(2);
    col.set_justify(Justify::end);
    Control &d = f.fixed(&col, 10, 10), &e = f.fixed(&col, 10, 20);
    e.set_align_self(AlignSelf::center);
    f.layout(col);
    CHECK(is(d.rect(), 0, 68, 50, 10));
    CHECK(is(e.rect(), 20, 80, 10, 20));
}

TEST(flex_skips_hidden_children_and_grows_to_its_minimum) {
    Fixture f;
    Control &col = f.make(LayoutKind::flex, nullptr, rect(5, 5, 0, 0));
    col.set_direction(Direction::column);
    col.set_gap(4);
    f.fixed(&col, 40, 10);
    f.fixed(&col, 500, 500).set_visible(false);
    f.fixed(&col, 60, 20).set_min_size(vec2(0, 30));
    CHECK(is(col.min_size(), 60, 44));
    f.layout(col);
    CHECK(is(col.rect(), 5, 5, 60, 44));
}

TEST(flex_padding_and_margins) {
    Fixture f;
    Control &col = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 0));
    col.set_direction(Direction::column);
    col.set_gap(2);
    col.set_padding(edges(10, 5, 20, 15));
    Control &a = f.fixed(&col, 10, 10), &b = f.fixed(&col, 10, 10);
    a.set_margin(edges(1, 2, 3, 4));
    b.set_align_self(AlignSelf::start);
    CHECK(is(col.min_size(), 14 + 30, 28 + 20));
    f.layout(col);
    CHECK_EQ(col.rect().h, 48);
    CHECK(is(a.rect(), 11, 7, 100 - 30 - 4, 10));
    CHECK(is(b.rect(), 10, 5 + 16 + 2, 10, 10));
    CHECK(is(col.content_rect(), 10, 5, 70, 28));
}

// ---- flex: wrapped lines ----

TEST(flex_wraps_a_row_and_measures_it_at_its_width) {
    Fixture f;
    Control &row = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 0));
    row.set_wrap(true);
    row.set_gap(4);
    for (int i = 0; i < 5; ++i) f.fixed(&row, 30, 10);
    CHECK_EQ(row.min_size().x, 30);              // one child a line at the narrowest
    CHECK_EQ(row.height_for(100), 10 + 4 + 10);  // three, then two
    f.layout(row);
    CHECK_EQ(row.rect().h, 24);
    const float at[5][2] = {{0, 0}, {34, 0}, {68, 0}, {0, 14}, {34, 14}};
    for (std::size_t i = 0; i < 5; ++i) CHECK(is(row.children()[i]->rect(), at[i][0], at[i][1], 30, 10));
}

TEST(flex_wrapped_lines_share_the_room_across) {
    Fixture f;
    Control &row = f.make(LayoutKind::flex, nullptr, rect(0, 0, 60, 40));
    row.set_wrap(true);
    for (int i = 0; i < 4; ++i) f.fixed(&row, 30, 10);
    f.layout(row);
    CHECK(is(row.children()[1]->rect(), 30, 0, 30, 20));
    CHECK(is(row.children()[2]->rect(), 0, 20, 30, 20));

    Control &col = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 25));
    col.set_direction(Direction::column);
    col.set_wrap(true);
    col.set_align(Align::start);
    for (int i = 0; i < 3; ++i) f.fixed(&col, 20, 10);
    f.layout(col);   // it wraps at its height; the second line starts halfway
    CHECK(is(col.children()[1]->rect(), 0, 10, 20, 10));
    CHECK(is(col.children()[2]->rect(), 50, 0, 20, 10));
}

TEST(flex_shares_of_a_room_fill_one_line) {
    // Thirds of the width add up to it only nearly: they still fit.
    Fixture f;
    Control &row = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 0));
    row.set_wrap(true);
    for (int i = 0; i < 3; ++i) f.fixed(&row, 10, 10).set_basis(100.0f / 3.0f);
    f.layout(row);
    CHECK_EQ(row.children()[2]->rect().y, 0);
}

// ---- height for width ----

TEST(text_gets_its_height_at_the_width_it_is_given) {
    Fixture f;
    Control &col = f.make(LayoutKind::flex, nullptr, rect(0, 0, 120, 0));
    col.set_direction(Direction::column);
    Control &text = f.text(&col, 600, 10), &below = f.fixed(&col, 5, 5);
    f.layout(col);
    CHECK(is(text.rect(), 0, 0, 120, 50));
    CHECK(is(below.rect(), 0, 50, 120, 5));
    CHECK_EQ(col.rect().h, 55);
    col.set_size(vec2(60, 0));   // narrower: higher, in one pass
    f.layout(col);
    CHECK(is(text.rect(), 0, 0, 60, 100));
}

TEST(height_for_width_reaches_through_containers) {
    Fixture f;
    Control &panel = f.make(LayoutKind::panel, nullptr, rect(0, 0, 140, 0));
    panel.set_padding(edges(10, 10, 10, 10));
    Control &grid = f.make(LayoutKind::grid, &panel);
    grid.set_anchor(Anchor::full());
    grid.set_columns(1);
    Control &text = f.text(&grid, 600, 10);
    text.set_grow(1);
    f.layout(panel);
    CHECK(is(text.rect(), 0, 0, 120, 50));
    CHECK_EQ(panel.rect().h, 70);

    // Stretched, but only up to its maximum: measured there.
    Control &wide = f.make(LayoutKind::panel, nullptr, rect(0, 0, 300, 0));
    Control &narrow = f.text(&wide, 600, 10);
    narrow.set_anchor(Anchor::full());
    narrow.set_max_size(vec2(100, unlimited));
    f.layout(wide);
    CHECK(is(narrow.rect(), 0, 0, 100, 60));
    CHECK_EQ(wide.rect().h, 60);

    // A column that wraps measures a stretched text at its own width.
    Control &col = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 200));
    col.set_direction(Direction::column);
    col.set_wrap(true);
    Control &t = f.text(&col, 600, 10);
    f.layout(col);
    CHECK(is(t.rect(), 0, 0, 100, 60));
}

TEST(each_control_is_measured_once_a_layout) {
    Fixture f;
    Control &outer = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 0));
    Control &inner = f.make(LayoutKind::flex, &outer);
    for (int i = 0; i < 3; ++i) f.fixed(&inner, 10, 10).set_grow(1);
    f.content.measured = 0;
    f.layout(outer);
    CHECK_EQ(f.content.measured, 3);
}

// ---- grid, center ----

TEST(grid_columns_and_rows) {
    Fixture f;
    Control &grid = f.make(LayoutKind::grid, nullptr, rect(0, 0, 100, 50));
    grid.set_gap(10);
    Control &a = f.fixed(&grid, 20, 10), &b = f.fixed(&grid, 30, 15), &c = f.fixed(&grid, 25, 5);
    b.set_grow(1);
    CHECK(is(grid.min_size(), 65, 30));   // columns 25 + 30, rows 15 + 5
    f.layout(grid);                        // b's column takes the free 35, its row the free 20
    CHECK(is(a.rect(), 0, 0, 25, 35));
    CHECK(is(b.rect(), 35, 0, 65, 35));
    CHECK(is(c.rect(), 0, 45, 25, 5));
}

TEST(grid_cells_place_children) {
    Fixture f;
    Control &grid = f.make(LayoutKind::grid, nullptr, rect(0, 0, 100, 40));
    Control &a = f.fixed(&grid, 10, 10), &b = f.fixed(&grid, 10, 10);
    a.set_grow(1);
    a.set_justify_self(AlignSelf::end);
    a.set_align_self(AlignSelf::center);
    f.layout(grid);
    CHECK(is(a.rect(), 80, 15, 10, 10));   // column 0 took the 80 free pixels
    CHECK(is(b.rect(), 90, 0, 10, 40));

    Control &boxed = f.make(LayoutKind::grid);
    boxed.set_padding(edges(3, 3, 3, 3));
    for (int i = 0; i < 4; ++i) f.fixed(&boxed, 10, 10).set_margin(edges(1, 1, 1, 1));
    CHECK(is(boxed.min_size(), 30, 30));
    f.layout(boxed);
    CHECK(is(boxed.children()[0]->rect(), 4, 4, 10, 10));
    CHECK(is(boxed.children()[3]->rect(), 16, 16, 10, 10));
}

TEST(center_with_padding_and_margin) {
    Fixture f;
    Control &c = f.make(LayoutKind::center, nullptr, rect(0, 0, 100, 60));
    c.set_padding(edges(0, 0, 20, 0));
    Control &k = f.fixed(&c, 20, 10);
    k.set_margin(edges(0, 0, 0, 10));
    CHECK(is(c.min_size(), 40, 20));
    f.layout(c);
    CHECK(is(k.rect(), 30, 20, 20, 10));
}

// ---- anchors ----

TEST(anchors_stretch_with_offsets_or_pin_a_point) {
    Fixture f;
    Control &p = f.make(LayoutKind::place, nullptr, rect(0, 0, 200, 100));
    Control &full = f.make(LayoutKind::place, &p);
    full.set_anchor(Anchor::full());
    full.set_offset(edges(10, 10, 10, 10));
    Control &corner = f.make(LayoutKind::place, &p, rect(-5, -5, 30, 20));
    corner.set_anchor(Anchor::point(1, 1));
    Control &centre = f.fixed(&p, 40, 20);
    centre.set_anchor(Anchor::point(0.5f, 0.5f));
    Control &bar = f.make(LayoutKind::place, &p, rect(0, 2, 0, 12));
    bar.set_anchor(Anchor{0, 0, 1, 0});
    bar.set_offset(edges(4, 0, 4, 0));
    Control &free = f.fixed(&p, 50, 30);   // no anchor: where it was put, at least its minimum
    free.set_position(vec2(7, 8));
    free.set_size(vec2(10, 0));
    f.layout(p);
    CHECK(is(full.rect(), 10, 10, 180, 80));
    CHECK(is(corner.rect(), 165, 75, 30, 20));
    CHECK(is(centre.rect(), 80, 40, 40, 20));
    CHECK(is(bar.rect(), 4, 2, 192, 12));
    CHECK(is(free.rect(), 7, 8, 50, 30));
}

TEST(anchors_are_fractions_of_the_rectangle_inside_the_padding) {
    Fixture f;
    Control &p = f.make(LayoutKind::place, nullptr, rect(0, 0, 200, 100));
    p.set_padding(edges(10, 20, 30, 40));
    Control &full = f.make(LayoutKind::place, &p);
    full.set_anchor(Anchor::full());
    full.set_offset(edges(5, 5, 5, 5));
    Control &corner = f.make(LayoutKind::place, &p, rect(0, 0, 30, 20));
    corner.set_anchor(Anchor::point(1, 1));
    f.layout(p);
    CHECK(is(full.rect(), 15, 25, 150, 30));
    CHECK(is(corner.rect(), 140, 40, 30, 20));
}

TEST(panel_is_as_big_as_its_anchored_contents) {
    Fixture f;
    Control &panel = f.make(LayoutKind::panel);
    panel.set_padding(edges(6, 6, 6, 6));
    Control &col = f.make(LayoutKind::flex, &panel);
    col.set_direction(Direction::column);
    col.set_anchor(Anchor::full());
    col.set_offset(edges(4, 4, 4, 4));
    f.fixed(&col, 100, 20);
    Control &last = f.fixed(&col, 80, 30);
    f.fixed(&panel, 500, 500);   // not anchored: not counted
    CHECK(is(panel.min_size(), 120, 70));
    f.layout(panel);
    CHECK(is(panel.rect(), 0, 0, 120, 70));
    f.tree.destroy(last);        // it shrinks with its contents
    f.layout(panel);
    CHECK(is(panel.rect(), 0, 0, 120, 40));
}

TEST(positions_survive_layouts_and_move) {
    Fixture f;
    Control &root = f.make(LayoutKind::place);
    root.set_anchor(Anchor::full());
    Control &corner = f.make(LayoutKind::place, &root, rect(-10, -10, 30, 20));
    corner.set_anchor(Anchor::point(1, 1));
    f.layout(root);
    CHECK(is(corner.rect(), 360, 270, 30, 20));
    root.mark_layout();
    f.layout(root);
    CHECK(is(corner.rect(), 360, 270, 30, 20));   // no drift
    corner.set_position(vec2(-50, -10));
    f.layout(root);
    CHECK_EQ(corner.rect().x, 320);
    CHECK(corner.move_to(vec2(321, 270)));        // a pixel to the right of where it is
    CHECK_EQ(corner.position().x, -49);
    f.layout(root);
    CHECK(is(corner.rect(), 321, 270, 30, 20));

    Control &free = f.fixed(&root, 5, 5);
    f.layout(root);
    CHECK(free.move_to(vec2(3, 4)));
    CHECK(is(free.rect(), 3, 4, 5, 5));
    CHECK(!f.tree.needs_layout(root, vec2(400, 300)));   // moving alone changes no other control
}

// ---- roots ----

TEST(layout_runs_only_when_something_changed) {
    Fixture f;
    Control &root = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 100));
    root.set_direction(Direction::column);
    root.set_gap(4);
    Control &a = f.fixed(&root, 10, 10);
    CHECK(f.tree.layout(root, vec2(400, 300)));
    CHECK(!f.tree.layout(root, vec2(400, 300)));
    CHECK(!f.tree.layout(root, vec2(500, 300)));   // its size does not follow the canvas
    CHECK(!f.tree.layout(a, vec2(400, 300)));      // not a root
    a.set_min_size(vec2(0, 30));
    CHECK(f.tree.layout(root, vec2(400, 300)));
    CHECK_EQ(a.rect().h, 30);
    a.set_min_size(vec2(0, 30));                   // the same: nothing to do
    CHECK(!f.tree.layout(root, vec2(400, 300)));
    Control &b = f.fixed(&root, 10, 10);
    f.layout(root);
    CHECK_EQ(b.rect().y, 34);
    a.set_visible(false);
    f.layout(root);
    CHECK_EQ(b.rect().y, 0);
    f.tree.detach(b);
    CHECK(f.tree.needs_layout(root, vec2(400, 300)));
    CHECK(f.tree.needs_layout(b, vec2(400, 300)));   // a root of its own now
}

TEST(an_anchored_root_follows_the_canvas) {
    Fixture f;
    Control &root = f.make(LayoutKind::place);
    root.set_anchor(Anchor::full());
    f.layout(root, 400, 300);
    CHECK(is(root.rect(), 0, 0, 400, 300));
    CHECK(!f.tree.layout(root, vec2(400, 300)));
    f.layout(root, 500, 200);
    CHECK(is(root.rect(), 0, 0, 500, 200));
    CHECK(!f.tree.layout(root, vec2(500, 200)));
    f.tree.layout(root, vec2(std::numeric_limits<float>::quiet_NaN(), 200));   // no size: none
    CHECK(is(root.rect(), 0, 0, 0, 200));
    CHECK(!f.tree.layout(root, vec2(std::numeric_limits<float>::quiet_NaN(), 200)));
}

TEST(design_size_scales_a_root) {
    Fixture f;
    Control &root = f.make(LayoutKind::place);
    root.set_design_size(vec2(200, 100));
    Control &corner = f.make(LayoutKind::place, &root, rect(0, 0, 20, 10));
    corner.set_anchor(Anchor::point(1, 1));
    f.layout(root);   // the scale is min(2, 3) = 2; the root grows along the longer axis
    CHECK(is(root.rect(), 0, 0, 200, 150));
    CHECK(is(corner.rect(), 180, 140, 20, 10));
    CHECK(root.root_transform().scale == 2 && root.root_transform().x == 0 && root.root_transform().y == 0);
    root.set_scale_mode(ScaleMode::fit);
    f.layout(root);
    CHECK(is(root.rect(), 0, 0, 200, 100));
    CHECK(root.root_transform().scale == 2 && root.root_transform().x == 0 && root.root_transform().y == 50);
    root.set_design_size(std::nullopt);
    f.layout(root);
    CHECK_EQ(root.root_transform().scale, 1);
    CHECK_EQ(root.root_transform().y, 0);
}

// ---- scroll ----

TEST(scroll_contents_and_offsets) {
    Fixture f;
    Control &s = f.make(LayoutKind::scroll, nullptr, rect(10, 10, 100, 100));
    s.set_gutter(11);
    Control &col = f.make(LayoutKind::flex, &s);
    col.set_direction(Direction::column);
    for (int i = 0; i < 10; ++i) f.fixed(&col, 0, 40);
    CHECK(is(s.min_size(), 11, 0));   // the gutter across; nothing along the axis that scrolls
    f.layout(s);
    CHECK(is(s.contents_size(), 89, 400));
    CHECK(is(s.view_size(), 89, 100));
    CHECK(is(s.max_scroll(), 0, 300));
    CHECK(s.scroll_to(vec2(5, 80)));
    CHECK(is(s.scroll_offset(), 0, 80));
    CHECK(is(col.rect(), 0, -80, 89, 400));
    CHECK(!f.tree.needs_layout(s, vec2(400, 300)));
    s.scroll_to(vec2(0, 10000));
    CHECK(is(s.scroll_offset(), 0, 300));
    CHECK(!s.scroll_to(vec2(0, std::numeric_limits<float>::quiet_NaN())));
    CHECK(is(s.scroll_offset(), 0, 300));
    s.scroll_to(vec2(0, -5));

    CHECK(s.reveal(*col.children()[5]));   // 200..240
    CHECK_EQ(s.scroll_offset().y, 140);
    CHECK(s.reveal(*col.children()[1]));
    CHECK_EQ(s.scroll_offset().y, 40);
    CHECK(!s.reveal(*col.children()[2]));  // in view already
    CHECK(!s.reveal(s));

    s.scroll_to(vec2(0, 300));
    while (col.children().size() > 5) f.tree.destroy(*col.children()[5]);
    f.layout(s);                           // less to scroll: the offset stays inside it
    CHECK_EQ(s.scroll_offset().y, 100);
    CHECK_EQ(col.rect().y, -100);
}

TEST(scroll_padding_margin_and_maximum) {
    Fixture f;
    Control &s = f.make(LayoutKind::scroll, nullptr, rect(0, 0, 100, 50));
    s.set_gutter(11);
    s.set_padding(edges(4, 6, 4, 6));
    Control &k = f.fixed(&s, 10, 200);
    k.set_margin(edges(0, 2, 0, 3));
    f.layout(s);
    CHECK(is(s.view_size(), 81, 38));
    CHECK_EQ(s.contents_size().y, 205);
    CHECK(is(k.rect(), 4, 8, 81, 200));
    s.scroll_to(vec2(0, 10));
    CHECK_EQ(k.rect().y, -2);

    Control &t = f.make(LayoutKind::scroll, nullptr, rect(0, 0, 200, 50));
    Control &small = f.fixed(&t, 10, 10);
    small.set_max_size(vec2(60, 30));
    f.layout(t);
    CHECK(is(small.rect(), 0, 0, 60, 30));
}

TEST(scroll_sideways_takes_the_height_of_its_contents) {
    Fixture f;
    Control &col = f.make(LayoutKind::flex, nullptr, rect(0, 0, 100, 0));
    col.set_direction(Direction::column);
    col.set_align(Align::start);
    Control &s = f.make(LayoutKind::scroll, &col);
    s.set_scroll_axes(true, false);
    s.set_min_size(vec2(100, 0));
    s.set_gutter(7);
    Control &t = f.text(&s, 600, 10);
    f.layout(col);
    CHECK(is(s.rect(), 0, 0, 100, 60 + 7));
    CHECK(is(t.rect(), 0, 0, 100, 67));
}

// ---- custom containers, and changes during a layout ----

namespace {

/* Places its children in one pile, each a pixel further down, and changes them as a
   list that recycles its rows does. */
struct Pile : Content {
    bool ok = true;
    Control *outside = nullptr;
    void arrange(Control &c, Rect content) override {
        Tree &tree = c.tree();
        if (c.children().empty()) {
            for (int i = 0; i < 3; ++i) {
                Control &k = tree.create(LayoutKind::flex, this);
                ok = ok && tree.add_child(c, k);
                Control &leaf = tree.create(LayoutKind::place, this);
                ok = ok && tree.add_child(k, leaf);
            }
        }
        for (std::size_t i = 0; i < c.children().size(); ++i) {
            Control &k = *c.children()[i];
            const Vec2 before = k.min_size();   // measured, then changed: measured again
            k.children()[0]->set_user(20 | 7 << 16);
            k.children()[0]->mark_layout();
            ok = ok && float(before.y) <= 7 && float(k.min_size().y) == 7;
            ok = ok && tree.place_rounded(k, rect(float(content.x), float(content.y) + float(i) + 0.4f,
                                                  float(content.w), k.height_for(float(content.w))));
        }
        // The rest of the tree stays as it is.
        ok = ok && !tree.destroy(c) && !tree.detach(c) && !tree.add_child(*outside, *c.children()[0]);
        ok = ok && !tree.add_child(c, *outside) && !tree.layout(c.root(), vec2(1, 1));
    }
};

}  // namespace

TEST(custom_containers_may_make_their_children_while_they_arrange) {
    Pile pile;
    Tree tree;
    Control &root = tree.create();
    root.set_size(vec2(100, 100));
    Control &c = tree.create(LayoutKind::custom, &pile);
    c.set_size(vec2(50, 50));
    c.set_padding(edges(5, 5, 5, 5));
    tree.add_child(root, c);
    pile.outside = &tree.create();
    tree.add_child(root, *pile.outside);
    CHECK(tree.layout(root, vec2(400, 300)));
    CHECK(pile.ok);
    CHECK(c.children().size() == 3 && c.children()[2]->children().size() == 1);
    CHECK(is(c.children()[2]->rect(), 5, 7, 40, 7));
    CHECK(is(c.children()[2]->children()[0]->rect(), 0, 0, 20, 7));   // laid out in this pass
    CHECK(!tree.needs_layout(root, vec2(400, 300)));                  // and so not asked for again
    CHECK_EQ(tree.size(), 9);
}

TEST(measuring_changes_nothing_in_the_tree) {
    struct Meddler : ControlDelegate {
        bool refused = true;
        Vec2 content_size(Control &c, std::optional<float>) override {
            Tree &t = c.tree();
            refused = refused && !t.destroy(c) && !t.detach(c) && !t.add_child(c.root(), t.create());
            c.set_min_size(vec2(9, 9));   // counts from the next layout on
            return vec2(-4, std::numeric_limits<float>::quiet_NaN());   // no size at all: none
        }
    } meddler;
    Tree tree;
    Control &root = tree.create();
    Control &c = tree.create(LayoutKind::place, &meddler);
    tree.add_child(root, c);
    CHECK(tree.layout(root, vec2(100, 100)));
    CHECK(meddler.refused);
    CHECK(c.parent() == &root);
    CHECK(tree.layout(root, vec2(100, 100)));
    CHECK(is(c.rect(), 0, 0, 9, 9));
    CHECK(!tree.layout(root, vec2(100, 100)));
}
