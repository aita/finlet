/* Helpers for the tests of the control tree. */
#ifndef FINLET_TESTS_CONTROLS_HPP
#define FINLET_TESTS_CONTROLS_HPP

#include <cmath>
#include <cstdio>
#include <optional>

#include "check.hpp"
#include "finlet/control.hpp"

namespace controls {

using namespace finlet;

/* Controls whose content needs a fixed size: 16 bits of width and height in
   Control::user, plus a flag for text-like content of that area, as high as it
   needs to be at the width it gets (in lines 10 high). */
struct Content : ControlDelegate {
    static constexpr std::uint64_t flows = std::uint64_t{1} << 32;
    int measured = 0;
    int destroyed_count = 0;

    static float w(const Control &c) { return static_cast<float>(c.user() & 0xffff); }
    static float h(const Control &c) { return static_cast<float>((c.user() >> 16) & 0xffff); }

    Vec2 content_size(Control &c, std::optional<float> width) override {
        ++measured;
        if (!(c.user() & flows)) return vec2(w(c), h(c));
        // w x h: the text on one line; its narrowest width is 10.
        if (!width) return vec2(10, h(c));
        return vec2(10, h(c) * std::ceil(w(c) / std::fmax(10.0f, *width)));
    }
    bool height_depends_on_width(Control &c) override { return (c.user() & flows) != 0; }
    void destroyed(Control &) override { ++destroyed_count; }
};

struct Fixture {
    Content content;
    Tree tree;

    Control &make(LayoutKind kind, Control *parent = nullptr, Rect r = rect(0, 0, 0, 0)) {
        Control &c = tree.create(kind, &content);
        c.set_position(vec2(static_cast<float>(r.x), static_cast<float>(r.y)));
        c.set_size(vec2(static_cast<float>(r.w), static_cast<float>(r.h)));
        if (parent) tree.add_child(*parent, c);
        return c;
    }
    /* A control whose content is w x h (whole numbers). */
    Control &fixed(Control *parent, int w, int h) {
        Control &c = make(LayoutKind::place, parent);
        c.set_user(static_cast<std::uint64_t>(w) | static_cast<std::uint64_t>(h) << 16);
        return c;
    }
    /* Text w long on one line of height h. */
    Control &text(Control *parent, int w, int h) {
        Control &c = fixed(parent, w, h);
        c.set_user(c.user() | Content::flows);
        return c;
    }
    void layout(Control &root, float w = 400, float h = 300) { CHECK(tree.layout(root, vec2(w, h))); }
};

inline bool is(Rect r, float x, float y, float w, float h, float eps = 0.0f) {
    auto near = [eps](double a, double b) { return std::fabs(a - b) <= eps; };
    if (near(r.x, x) && near(r.y, y) && near(r.w, w) && near(r.h, h)) return true;
    std::printf("  got (%g, %g, %g, %g), expected (%g, %g, %g, %g)\n", double(r.x), double(r.y), double(r.w),
                double(r.h), double(x), double(y), double(w), double(h));
    return false;
}
inline bool is(Vec2 v, float x, float y) {
    if (equal(v, vec2(x, y))) return true;
    std::printf("  got (%g, %g), expected (%g, %g)\n", double(v.x), double(v.y), double(x), double(y));
    return false;
}

}  // namespace controls

#endif
