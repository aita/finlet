#include <cmath>

#include "controls.hpp"
#include "finlet/paint.hpp"
#include "finlet/scroll.hpp"
#include "finlet/theme.hpp"
#include "font.hpp"

using namespace controls;

namespace {

basic::Rect extent(const DrawList &l, std::size_t command) {
    const DrawCmd &c = l.commands()[command];
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (std::uint32_t i = c.index_offset; i < c.index_offset + c.index_count; ++i) {
        auto p = l.vertices()[l.indices()[i]].pos;
        x0 = std::fmin(x0, p.x);
        y0 = std::fmin(y0, p.y);
        x1 = std::fmax(x1, p.x);
        y1 = std::fmax(y1, p.y);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}
/* The colours in the order drawn, each once in a row. */
std::vector<std::uint32_t> colours(const DrawList &l) {
    std::vector<std::uint32_t> out;
    for (std::uint32_t i : l.indices())
        if (out.empty() || out.back() != l.vertices()[i].color) out.push_back(l.vertices()[i].color);
    return out;
}
double area(const DrawList &l) {
    double sum = 0;
    for (std::size_t i = 0; i + 2 < l.indices().size(); i += 3) {
        auto a = l.vertices()[l.indices()[i]].pos, b = l.vertices()[l.indices()[i + 1]].pos,
             c = l.vertices()[l.indices()[i + 2]].pos;
        sum += std::fabs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) * 0.5;
    }
    return sum;
}

const Color red = rgba8(255, 0, 0), green = rgba8(0, 255, 0), blue = rgba8(0, 0, 255);

struct Paint : Fixture {
    DrawList list;
    Fonts fonts;
    Painter painter{list, fonts};

    Control &box(Control *parent, Rect r, Color c) {
        Control &b = tree.create();
        b.set_position(vec2(static_cast<float>(r.x), static_cast<float>(r.y)));
        b.set_size(vec2(static_cast<float>(r.w), static_cast<float>(r.h)));
        b.set_style(style::background, c);
        if (parent) tree.add_child(*parent, b);
        return b;
    }
    void draw(Control &root) {
        tree.layout(root, vec2(400, 300));
        list.clear();
        paint(root, painter);
    }
};

}  // namespace

TEST(draw_rounded_outline) {
    DrawList l;
    l.stroke_rounded_rect(rect(0, 0, 40, 20), 8, 2, red);
    CHECK_EQ(l.commands().size(), 1);
    CHECK(is(as<Rect>(extent(l, 0)), 0, 0, 40, 20, 0.01f));
    double outer = 40 * 20 - (4 - 3.14159) * 64, inner = 36 * 16 - (4 - 3.14159) * 36;
    CHECK_NEAR(area(l), outer - inner, 2.5);
    l.clear();
    l.stroke_rounded_rect(rect(0, 0, 40, 20), 0, 2, red);
    CHECK_NEAR(area(l), 40 * 20 - 36 * 16, 0.01);
    l.clear();
    l.stroke_rounded_rect(rect(0, 0, 40, 20), 8, 0, red);
    CHECK(l.indices().empty());
}

TEST(draw_polyline) {
    DrawList l;
    const Vec2 corner[] = {vec2(0, 0), vec2(20, 0), vec2(20, 0), vec2(20, 20)};
    l.polyline(corner, 4, red);
    CHECK_NEAR(area(l), 160, 0.01);    // no overlap, no gap at the corner
    CHECK(is(as<Rect>(extent(l, 0)), 0, -2, 22, 22, 0.01f));
    l.clear();
    const Vec2 square[] = {vec2(0, 0), vec2(20, 0), vec2(20, 20), vec2(0, 20)};
    l.polyline(square, 2, red, true);
    CHECK_NEAR(area(l), 22 * 22 - 18 * 18, 0.01);
    l.clear();
    const Vec2 back[] = {vec2(0, 0), vec2(20, 0), vec2(0, 0)};
    l.polyline(back, 2, red);
    for (const Vertex &v : l.vertices()) CHECK(std::isfinite(v.pos.x) && std::isfinite(v.pos.y));
    l.clear();
    l.polyline({back, 1}, 2, red);
    CHECK(l.indices().empty());
}

TEST(draw_feathered) {
    // What a pixel of the screen gets: the colour at its middle.
    auto alpha = [](const DrawList &l, float x, float y) {
        float a = 0;
        for (std::size_t i = 0; i + 2 < l.indices().size(); i += 3) {
            const Vertex &p = l.vertices()[l.indices()[i]], &q = l.vertices()[l.indices()[i + 1]],
                         &r = l.vertices()[l.indices()[i + 2]];
            float d = (q.pos.x - p.pos.x) * (r.pos.y - p.pos.y) - (r.pos.x - p.pos.x) * (q.pos.y - p.pos.y);
            if (std::fabs(d) < 1e-6f) continue;
            float u = ((x - p.pos.x) * (r.pos.y - p.pos.y) - (r.pos.x - p.pos.x) * (y - p.pos.y)) / d;
            float v = ((q.pos.x - p.pos.x) * (y - p.pos.y) - (x - p.pos.x) * (q.pos.y - p.pos.y)) / d;
            if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
            auto of = [](const Vertex &w) { return static_cast<float>(w.color >> 24) / 255.0f; };
            a = std::fmax(a, of(p) * (1 - u - v) + of(q) * u + of(r) * v);
        }
        return a;
    };
    DrawList l;
    l.set_feather(1);
    l.fill_rounded_rect(rect(10, 10, 20, 20), 6, red);
    CHECK_NEAR(alpha(l, 20.5f, 10.5f), 1, 0.01);    // its straight sides are sharp
    CHECK_NEAR(alpha(l, 20.5f, 9.5f), 0, 0.01);
    CHECK_NEAR(alpha(l, 10.5f, 10.5f), 0, 0.01);
    float edge = alpha(l, 11.5f, 11.5f);             // and the corner fades
    CHECK(edge > 0.05f && edge < 0.95f);
    l.clear();
    l.stroke_rounded_rect(rect(10, 10, 20, 20), 6, 1, red);
    CHECK_NEAR(alpha(l, 20.5f, 10.5f), 1, 0.01);
    CHECK_NEAR(alpha(l, 20.5f, 9.5f), 0, 0.01);
    CHECK_NEAR(alpha(l, 20.5f, 11.5f), 0, 0.01);
    l.clear();
    const Vec2 bent[] = {vec2(10, 10), vec2(20, 10), vec2(20, 20)};
    l.polyline(bent, 2, red);
    CHECK_NEAR(alpha(l, 15.5f, 9.5f), 1, 0.01);
    CHECK_NEAR(alpha(l, 15.5f, 8.5f), 0, 0.01);
    CHECK(alpha(l, 9.6f, 10.0f) > 0.8f && alpha(l, 7.9f, 10.0f) < 0.01f);    // a round end, outwards
    l.clear();
    const Vec2 left[] = {vec2(0, 0), vec2(0, 10), vec2(10, 10)}, right[] = {vec2(0, 0), vec2(10, 10), vec2(0, 10)};
    for (auto way : {std::span(left), std::span(right)}) {   // either winding
        l.clear();
        l.fill_convex(way, red);
        CHECK_NEAR(alpha(l, 0.5f, 6.5f), 1, 0.01);
        CHECK_NEAR(alpha(l, -0.5f, 6.5f), 0, 0.01);
    }
}

TEST(paint_on_whole_pixels) {
    Paint p;
    Painter fine(p.list, p.fonts, 1.25f);
    fine.fill_rect(rect(0.3f, 0, 10, 1), red);    // 0.375 to 12.875 pixels, and 1.25 high
    CHECK(is(as<Rect>(extent(p.list, 0)), 0, 0, 10.4f, 0.8f, 0.001f));
}

TEST(paint_in_order) {
    Paint p;
    Control &root = p.box(nullptr, rect(0, 0, 100, 100), red);
    p.box(&root, rect(10, 10, 20, 20), green);
    p.box(&root, rect(10, 10, 20, 20), blue).set_z(-1);
    p.draw(root);
    CHECK((colours(p.list) == std::vector{vertex_color(blue), vertex_color(red), vertex_color(green)}));
}

TEST(paint_transforms_and_clips) {
    Paint p;
    Control &root = p.box(nullptr, rect(5, 0, 100, 100), rgba8(0, 0, 0, 0));
    Control &a = p.box(&root, rect(10, 20, 40, 40), red);
    Control &b = p.box(&a, rect(10, 10, 100, 10), green);
    a.set_scale(2);
    a.set_pivot(vec2(0, 0));
    a.set_clips(true);
    p.draw(root);
    CHECK_EQ(p.list.commands().size(), 2);
    CHECK(is(as<Rect>(extent(p.list, 0)), 15, 20, 80, 80));
    CHECK(is(as<Rect>(extent(p.list, 1)), 35, 40, 200, 20));
    CHECK(equal(p.list.commands()[1].clip, basic::Rect{15, 20, 80, 80}));
    // As drawn is as hit.
    CHECK(is(b.window_rect(), 35, 40, 200, 20));
    a.set_visible(false);
    p.draw(root);
    CHECK(p.list.indices().empty());
}

TEST(paint_opacity) {
    Paint p;
    Control &root = p.box(nullptr, rect(0, 0, 10, 10), red);
    p.box(&root, rect(0, 0, 10, 10), green).set_opacity(0.5f);
    CHECK(root.set_opacity(0.5f));
    CHECK(!root.set_opacity(1.5f));
    CHECK(!root.set_opacity(-1));
    p.draw(root);
    auto c = colours(p.list);
    CHECK_EQ(c.size(), 2);
    CHECK_EQ(c[0] >> 24, 128);
    CHECK_EQ(c[1] >> 24, 64);
}

TEST(paint_box_and_ring) {
    Paint p;
    Control &root = p.box(nullptr, rect(0, 0, 50, 20), red);
    root.set_style(style::border_width, 2.0f);
    root.set_style(style::border_color, green);
    p.tree.set_default_theme(default_theme(p.tree.styles()));
    p.draw(root);
    CHECK_EQ(colours(p.list).size(), 2);
    CHECK_NEAR(area(p.list), 50 * 20 + (50 * 20 - 46 * 16), 0.01);
    root.set_focusable(true);
    Router router(p.tree);
    router.set_window_size(0, vec2(400, 300));
    router.add_root(root);
    Event tab;
    tab.type = EventType::key_down;
    tab.key = Key::tab;
    router.handle(tab);
    CHECK(router.is_focused(root));
    p.draw(root);
    CHECK_EQ(colours(p.list).size(), 3);
    CHECK(is(as<Rect>(extent(p.list, 0)), -2, -2, 54, 24, 0.01f));    // around it
}

TEST(paint_box_with_gradient_and_shadow) {
    Paint p;
    Control &c = p.box(nullptr, rect(0, 0, 100, 50), red);
    const Color two[] = {red, blue};
    c.set_style(style::background, gradient(two));
    c.set_style(style::shadow, Shadow{vec2(5, 10), 0.0f, 2.0f, green});
    c.set_position(vec2(20, 20));
    p.draw(c);
    CHECK((colours(p.list) == std::vector<std::uint32_t>{vertex_color(green), vertex_color(red), vertex_color(blue), vertex_color(red),
                                                         vertex_color(blue)}));
    CHECK(is(as<Rect>(extent(p.list, 0)), 20, 20, 107, 62));
    c.set_opacity(0.0f);
    p.draw(c);
    for (const Vertex &v : p.list.vertices()) CHECK_EQ(v.color, 0u);
}

TEST(paint_nine_slice) {
    Paint p;
    NineSlice n;
    n.texture = TextureId::program_texture(1);
    n.size = vec2(30, 30);
    n.insets = edges(10, 10, 10, 10);
    p.painter.nine_slice(rect(0, 0, 100, 50), n);
    CHECK_EQ(p.list.vertices().size(), 36);
    CHECK_NEAR(area(p.list), 5000, 0.01);
    // The middle's top-left corner.
    CHECK_NEAR(p.list.vertices()[16].pos.x, 10, 0.001);
    CHECK_NEAR(p.list.vertices()[16].uv.x, 1.0 / 3, 0.001);
    p.list.clear();
    p.painter.nine_slice(rect(0, 0, 10, 50), n);    // its borders do not fit
    CHECK_NEAR(area(p.list), 500, 0.01);
}

TEST(paint_text) {
    Paint p;
    auto file = test_font::latin();
    FontId font = p.fonts.add(file);
    CHECK(font != 0);
    TextBox how{font, 20, red, TextAlign::center, TextAlign::center};
    CHECK(is(text_size(p.fonts, "HH", how), 24, 20));
    p.painter.save();
    p.painter.translate(vec2(100, 0));
    p.painter.zoom(2);
    p.painter.text("HH", rect(0, 0, 100, 40), how);
    p.painter.restore();
    auto e = extent(p.list, 0);
    CHECK_NEAR(e.x + e.w * 0.5f, 200, 2);
    CHECK_NEAR(e.y + e.h * 0.5f, 40, 3);
    CHECK_NEAR(e.w, 44, 4);
    p.list.clear();
    how.overflow = TextOverflow::clip;
    p.painter.text("HH", rect(0, 0, 10, 40), how);
    CHECK(equal(p.list.commands()[0].clip, basic::Rect{0, 0, 10, 40}));
    CHECK_NEAR(p.painter.text(font, 20, "HH", vec2(5, 20), red), 29, 0.01);
    how.wrap = true;
    CHECK(is(text_size(p.fonts, "HH HH", how, 30.0f), 24, 45));
}

TEST(paint_scroll_bars) {
    ScrollDelegate bars;    // (outlives the tree)
    Paint p;
    p.tree.set_default_theme(default_theme(p.tree.styles(), ThemeKind::dark, ThemeLook::slate));    // (it shows the track)
    Control &scroll = p.tree.create(LayoutKind::scroll, &bars);
    scroll.set_type(p.tree.styles()->find("Scroll"));
    scroll.set_size(vec2(100, 100));
    p.box(&scroll, rect(0, 0, 0, 0), red).set_min_size(vec2(20, 400));
    p.draw(scroll);
    // The contents, clipped; then the track and the thumb over them.
    CHECK_EQ(p.list.commands().size(), 2);
    if (p.list.commands().size() != 2) return;
    CHECK(is(as<Rect>(extent(p.list, 1)), 92, 0, 8, 100, 0.01f));
    CHECK_EQ(colours(p.list).size(), 3);
}

TEST(a_draw_cannot_change_the_tree) {
    struct Rude : ControlDelegate {
        Control *other = nullptr, *box = nullptr;
        int refused = 0;
        void draw(Control &c, Painter &) override {
            Tree &t = c.tree();
            refused += !t.destroy(*other);
            refused += !t.detach(*other);
            refused += !t.add_child(*box, c);
            refused += !t.layout(c.root(), vec2(10, 10));
        }
    } rude;
    Paint p;
    Control &root = p.box(nullptr, rect(0, 0, 100, 100), red);
    Control &first = p.tree.create(LayoutKind::place, &rude);
    p.tree.add_child(root, first);
    rude.other = &p.box(&root, rect(0, 0, 10, 10), blue);
    rude.box = &p.box(&root, rect(20, 0, 10, 10), green);
    const ControlId other = rude.other->id();
    p.draw(root);
    CHECK_EQ(rude.refused, 4);
    CHECK(p.tree.get(other) && first.parent() == &root);
    CHECK(p.tree.destroy(*rude.other) && !p.tree.get(other));    // now it can
}
