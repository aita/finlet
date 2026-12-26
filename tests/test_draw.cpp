#include <cmath>
#include <limits>

#include "check.hpp"
#include "finlet/draw.hpp"

using namespace finlet;

namespace {

const Color red = rgba8(255, 0, 0, 255);

/* Every index names a vertex of the list, and the commands cover the indices
   in order, without gaps. */
void check_well_formed(const DrawList &dl) {
    for (std::uint32_t i : dl.indices()) CHECK(i < dl.vertices().size());
    std::uint32_t next = 0;
    for (const DrawCmd &cmd : dl.commands()) {
        CHECK_EQ(cmd.index_offset, next);
        CHECK(cmd.index_count > 0);
        CHECK_EQ(cmd.index_count % 3, 0);
        CHECK(!is_empty(cmd.clip));
        next += cmd.index_count;
    }
    CHECK_EQ(next, dl.indices().size());
}

}  // namespace

TEST(fill_rect_makes_one_quad) {
    DrawList dl;
    dl.fill_rect(rect(1, 2, 3, 4), red);
    CHECK_EQ(dl.vertices().size(), 4);
    CHECK_EQ(dl.indices().size(), 6);
    CHECK_EQ(dl.commands().size(), 1);
    CHECK(dl.commands()[0].texture.none());
    CHECK(equal(dl.commands()[0].clip, DrawList::no_clip));
    CHECK(equal(dl.vertices()[2].pos, vec2(4, 6)));
    CHECK_EQ(dl.vertices()[0].color, vertex_color(red));
    check_well_formed(dl);
}

TEST(empty_shapes_draw_nothing) {
    DrawList dl;
    dl.fill_rect(rect(0, 0, 0, 10), red);
    dl.line(vec2(1, 1), vec2(1, 1), 2, red);
    dl.line(vec2(0, 0), vec2(5, 5), 0, red);
    const Vec2 two[2] = {vec2(0, 0), vec2(1, 1)};
    dl.fill_convex(two, red);
    dl.stroke_rect(rect(0, 0, 10, 10), 0, red);
    CHECK(dl.vertices().empty());
    CHECK(dl.commands().empty());
}

TEST(same_state_shares_a_command) {
    DrawList dl;
    dl.fill_rect(rect(0, 0, 1, 1), red);
    dl.line(vec2(0, 0), vec2(5, 0), 1, red);
    dl.fill_rounded_rect(rect(0, 0, 20, 10), 3, red);
    CHECK_EQ(dl.commands().size(), 1);
    check_well_formed(dl);
}

TEST(clip_change_starts_a_command) {
    DrawList dl;
    dl.fill_rect(rect(0, 0, 1, 1), red);
    dl.push_clip(rect(0, 0, 50, 50));
    dl.fill_rect(rect(0, 0, 1, 1), red);
    dl.pop_clip();
    dl.fill_rect(rect(0, 0, 1, 1), red);
    CHECK_EQ(dl.commands().size(), 3);
    CHECK(equal(dl.commands()[1].clip, rect(0, 0, 50, 50)));
    CHECK(equal(dl.commands()[2].clip, DrawList::no_clip));
    check_well_formed(dl);
}

TEST(nested_clips_intersect) {
    DrawList dl;
    dl.push_clip(rect(0, 0, 50, 50));
    dl.push_clip(rect(40, 40, 50, 50));
    CHECK(equal(dl.clip(), rect(40, 40, 10, 10)));
    dl.pop_clip();
    CHECK(equal(dl.clip(), rect(0, 0, 50, 50)));
    dl.pop_clip();
    dl.pop_clip();   // unbalanced: ignored
    CHECK(equal(dl.clip(), DrawList::no_clip));
}

TEST(empty_clip_skips_shapes) {
    DrawList dl;
    dl.push_clip(rect(0, 0, 10, 10));
    dl.push_clip(rect(20, 20, 10, 10));
    dl.fill_rect(rect(0, 0, 100, 100), red);
    dl.image(rect(0, 0, 5, 5), TextureId::program_texture(7));
    CHECK(dl.vertices().empty());
    CHECK(dl.commands().empty());
}

TEST(nan_or_negative_clip_draws_nothing) {
    DrawList dl;
    dl.push_clip(rect(0, 0, std::nanf(""), 10));
    dl.fill_rect(rect(0, 0, 5, 5), red);
    dl.pop_clip();
    dl.push_clip(rect(0, 0, -5, 10));
    dl.fill_rect(rect(0, 0, 5, 5), red);
    CHECK(dl.vertices().empty());
    CHECK(dl.commands().empty());
}

TEST(huge_radius_is_safe) {
    DrawList dl;
    dl.fill_rounded_rect(rect(0, 0, 1.0e30f, 1.0e30f), 1.0e30f, red);
    dl.fill_rounded_rect(rect(0, 0, 10, 10), std::numeric_limits<float>::infinity(), red);
    check_well_formed(dl);
    CHECK(dl.vertices().size() <= 2 * 4 * 65);
}

TEST(texture_change_starts_a_command) {
    DrawList dl;
    dl.image(rect(0, 0, 10, 10), TextureId::program_texture(7), vec2(0, 0), vec2(0.5f, 0.25f));
    dl.image(rect(0, 0, 10, 10), TextureId::program_texture(7));
    dl.fill_rect(rect(0, 0, 1, 1), red);
    CHECK_EQ(dl.commands().size(), 2);
    CHECK(dl.commands()[0].texture == TextureId::program_texture(7));
    CHECK(dl.commands()[1].texture.none());
    // The first image's corners carry its uv rectangle, clockwise from the top-left.
    CHECK(equal(dl.vertices()[1].uv, vec2(0.5f, 0)));
    CHECK(equal(dl.vertices()[2].uv, vec2(0.5f, 0.25f)));
    CHECK(equal(dl.vertices()[3].uv, vec2(0, 0.25f)));
    check_well_formed(dl);
}

TEST(rounded_rect_stays_inside_and_clamps) {
    DrawList dl;
    basic::Rect r{10, 10, 40, 20};
    dl.fill_rounded_rect(as<Rect>(r), 100, red);   // clamped to 10: the ends are half circles
    CHECK(dl.vertices().size() > 8);
    bool top = false, low = false, left = false, high = false;
    for (const Vertex &v : dl.vertices()) {
        CHECK(v.pos.x >= r.x - 1e-4f && v.pos.x <= right(r) + 1e-4f);
        CHECK(v.pos.y >= r.y - 1e-4f && v.pos.y <= bottom(r) + 1e-4f);
        top = top || std::fabs(v.pos.y - r.y) < 1e-4f;
        low = low || std::fabs(v.pos.y - bottom(r)) < 1e-4f;
        left = left || std::fabs(v.pos.x - r.x) < 1e-4f;
        high = high || std::fabs(v.pos.x - right(r)) < 1e-4f;
    }
    CHECK(top && low && left && high);
    check_well_formed(dl);
}

TEST(rounded_rect_without_radius_is_a_rect) {
    DrawList dl;
    dl.fill_rounded_rect(rect(0, 0, 10, 10), 0, red);
    CHECK_EQ(dl.vertices().size(), 4);
}

TEST(line_is_width_thick) {
    DrawList dl;
    dl.line(vec2(0, 0), vec2(10, 0), 4, red);
    CHECK_EQ(dl.vertices().size(), 4);
    float ymin = 1e9f, ymax = -1e9f;
    for (const Vertex &v : dl.vertices()) {
        ymin = std::fmin(ymin, v.pos.y);
        ymax = std::fmax(ymax, v.pos.y);
    }
    CHECK_NEAR(ymin, -2, 1e-5);
    CHECK_NEAR(ymax, 2, 1e-5);
}

TEST(stroke_rect_is_four_sides_inside) {
    DrawList dl;
    dl.stroke_rect(rect(0, 0, 10, 6), 2, red);
    CHECK_EQ(dl.vertices().size(), 16);
    for (const Vertex &v : dl.vertices()) {
        CHECK(v.pos.x >= 0 && v.pos.x <= 10);
        CHECK(v.pos.y >= 0 && v.pos.y <= 6);
    }
    check_well_formed(dl);
}

TEST(convex_polygon_is_a_fan) {
    DrawList dl;
    const Vec2 pentagon[5] = {vec2(0, 0), vec2(4, 0), vec2(5, 3), vec2(2, 5), vec2(-1, 3)};
    dl.fill_convex(pentagon, red);
    CHECK_EQ(dl.vertices().size(), 5);
    CHECK_EQ(dl.indices().size(), 9);
    check_well_formed(dl);
}

TEST(clear_keeps_nothing) {
    DrawList dl;
    dl.push_clip(rect(0, 0, 5, 5));
    dl.fill_rect(rect(0, 0, 1, 1), red);
    dl.clear();
    CHECK(dl.vertices().empty());
    CHECK(dl.indices().empty());
    CHECK(dl.commands().empty());
    CHECK(equal(dl.clip(), DrawList::no_clip));
}

TEST(draw_shade_cuts_at_each_colour) {
    DrawList l;
    const DrawList::Mark since = l.mark();
    l.fill_rect(rect(0, 0, 100, 40), rgba8(255, 255, 255));
    const Color colors[] = {rgba8(255, 0, 0), rgba8(0, 255, 0), rgba8(0, 0, 255)};
    const float at[] = {0.0f, 0.25f, 1.0f};
    l.shade(since, vec2(0, 0), vec2(100, 0), colors, at);
    double area = 0;
    bool middle = false;
    for (std::size_t i = 0; i < l.indices().size(); i += 3) {
        basic::Vec2 p[3];
        for (std::size_t j = 0; j < 3; ++j) {
            const Vertex &v = l.vertices()[l.indices()[i + j]];
            p[j] = v.pos;
            if (v.pos.x == 0.0f) CHECK_EQ(v.color, vertex_color(colors[0]));
            if (v.pos.x == 100.0f) CHECK_EQ(v.color, vertex_color(colors[2]));
            if (v.pos.x == 25.0f) {
                CHECK_EQ(v.color, vertex_color(colors[1]));
                middle = true;
            }
        }
        area += std::fabs((p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[1].y - p[0].y) * (p[2].x - p[0].x)) * 0.5;
    }
    CHECK(middle);
    CHECK_NEAR(area, 4000, 0.01);
    CHECK_EQ(l.commands().size(), 1);
    CHECK_EQ(l.commands()[0].index_count, l.indices().size());
}

TEST(draw_shade_keeps_soft_edges_and_what_was_before) {
    DrawList l;
    l.set_feather(1.0f);
    l.fill_rect(rect(0, 0, 10, 10), rgba8(1, 2, 3));
    const DrawList::Mark since = l.mark();
    l.fill_rounded_rect(rect(20, 0, 40, 40), 8, rgba8(255, 255, 255));
    const Color colors[] = {rgba8(255, 0, 0, 128), rgba8(0, 0, 255, 128)};
    const float at[] = {0.0f, 1.0f};
    l.shade(since, vec2(20, 0), vec2(60, 40), colors, at);
    for (std::size_t i = 0; i < 4; ++i) CHECK_EQ(l.vertices()[i].color, vertex_color(rgba8(1, 2, 3)));
    bool clear = false, half = false;
    for (std::size_t i = since.vertex; i < l.vertices().size(); ++i) {
        const std::uint32_t a = l.vertices()[i].color >> 24;
        CHECK(a <= 128);
        clear = clear || a == 0;
        half = half || a == 128;
    }
    CHECK(clear && half);
    l.shade(l.mark(), vec2(0, 0), vec2(1, 1), colors, at);    // nothing was drawn
    CHECK_EQ(l.commands().size(), 1);
}

TEST(draw_shadow_fades_outwards) {
    DrawList l;
    l.shadow(rect(0, 0, 100, 100), 10, 16, rgba8(0, 0, 0, 200));
    float left = 0.0f;
    std::uint32_t most = 0;
    for (const Vertex &v : l.vertices()) {
        left = std::fmin(left, v.pos.x);
        most = std::max(most, v.color >> 24);
        if (v.pos.x <= -20.0f) CHECK_EQ(v.color, 0u);
    }
    CHECK_NEAR(left, -20, 0.01);
    CHECK(most >= 195 && most <= 200);
    // A thing much smaller than the blur has a faint one.
    l.clear();
    l.shadow(rect(0, 0, 4, 4), 0, 32, rgba8(0, 0, 0, 200));
    most = 0;
    for (const Vertex &v : l.vertices()) most = std::max(most, v.color >> 24);
    CHECK(most > 0 && most < 20);
    // Without a blur it is the shape itself.
    l.clear();
    l.shadow(rect(0, 0, 10, 10), 0, 0, rgba8(0, 0, 0, 200));
    CHECK_EQ(l.vertices().size(), 4);
    l.clear();
    l.shadow(rect(0, 0, 0, 10), 0, 8, rgba8(0, 0, 0, 200));
    CHECK(l.vertices().empty());
}
