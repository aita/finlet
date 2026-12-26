/*
 * Drawing controls: the Painter that a control draws itself with, and `paint`, which draws
 * a root and what is inside it.
 *
 * A Painter draws into a DrawList in the space of the control being drawn: (0, 0) is its
 * top-left corner. It carries the control's place, its scale and its opacity, and the
 * window's own scale, so text is made for the pixels it ends up on.
 *
 * `paint` draws a control's box and content (ControlDelegate::draw), then the ones inside it
 * by Control::paint_order (those of a negative z before it), clipped where Control::clips
 * says so, then ControlDelegate::draw_over.
 */
#ifndef FINLET_PAINT_HPP
#define FINLET_PAINT_HPP

#include <cstdint>
#include <span>
#include <string_view>

#include "finlet/control.hpp"
#include "finlet/draw.hpp"
#include "finlet/memory.hpp"
#include "finlet/style.hpp"
#include "finlet/text.hpp"
#include "finlet/types.hpp"

namespace finlet {

/* What text does that does not fit its box. */
enum class TextOverflow : std::uint8_t {
    visible,    // it is drawn past the edges
    clip,
    ellipsis,   // lines that are too wide are shortened, lines past the height dropped
};

struct TextBox {
    FontId font = 0;
    float size = 16.0f;
    Color color = rgba8(255, 255, 255, 255);
    TextAlign x = TextAlign::start;
    TextAlign y = TextAlign::start;
    bool wrap = false;
    TextOverflow overflow = TextOverflow::visible;
};

class Painter {
public:
    /* `scale`: the window's framebuffer pixels to a logical pixel. */
    Painter(DrawList &list, Fonts &fonts, float scale = 1.0f) noexcept : list_(list), fonts_(fonts), scale_(scale) {}

    DrawList &list() const noexcept { return list_; }
    Fonts &fonts() const noexcept { return fonts_; }
    float window_scale() const noexcept { return scale_; }

    // ---- where and how ----
    /* From the space drawn in to the window's. */
    const Transform &transform() const noexcept { return now_.transform; }
    float opacity() const noexcept { return now_.opacity; }
    /* Until `restore`: what follows is drawn moved by (x, y), then `scale` times as big, and
       this much more see-through. */
    void save();
    void restore() noexcept;
    void translate(Vec2 by) noexcept;
    void zoom(float scale) noexcept;
    void fade(float opacity) noexcept;
    void push_clip(Rect r) { list_.push_clip(as<Rect>(window(r))); }
    void pop_clip() noexcept { list_.pop_clip(); }
    /* Whether nothing in the rectangle would show, for the clip. */
    bool clipped_away(Rect r) const noexcept { return is_empty(intersect(list_.clip(), window(r))); }

    // ---- shapes ----
    void fill_rect(Rect r, Color c, float radius = 0.0f);
    void fill_rect(Rect r, const Gradient &colors, float radius = 0.0f);
    /* What the rectangle keeps from the light: to draw before it. */
    void shadow(Rect r, const Shadow &shadow, float radius = 0.0f);
    /* The outline, inside the rectangle. */
    void stroke_rect(Rect r, float width, Color c, float radius = 0.0f);
    void line(Vec2 a, Vec2 b, float width, Color c);
    void polyline(std::span<const Vec2> points, float width, Color c, bool closed = false);
    /* Along a cubic Bezier curve, or smoothly through all the points (curve.hpp). */
    void curve(Vec2 a, Vec2 b, Vec2 c, Vec2 d, float width, Color color);
    void smooth_line(std::span<const Vec2> points, float width, Color c, bool closed = false);
    void fill_convex(std::span<const Vec2> points, Color c);
    void fill_circle(Vec2 centre, float radius, Color c);
    void stroke_circle(Vec2 centre, float radius, float width, Color c);
    void image(Rect r, TextureId texture, Vec2 uv0 = vec2(0.0f, 0.0f), Vec2 uv1 = vec2(1.0f, 1.0f),
               Color c = rgba8(255, 255, 255, 255));
    void nine_slice(Rect r, const NineSlice &slice);
    /* A style's background: a colour, a gradient, an image, or nothing. */
    void background(Rect r, const StyleValue &value, float radius = 0.0f);

    // ---- text ----
    /* One line from a baseline; returns the x after it. */
    float text(FontId font, float size, std::string_view text, Vec2 baseline, Color c);
    /* Text in a rectangle. */
    void text(std::string_view text, Rect r, const TextBox &how);

    // ---- styles ----
    /* The style values shadow, background, radius, border_color and border_width of a control (or a
       part of it, in these states), drawn in a rectangle. */
    void box(const Control &control, Rect r, StyleName part = {}) { box(control, r, part, control.states()); }
    void box(const Control &control, Rect r, StyleName part, StateMask states);
    /* The part focus_ring around a rectangle, while the control shows its focus. */
    void focus_ring(const Control &control, Rect r);
    /* The font, size and colour a control's text has. */
    TextBox text_style(const Control &control, StyleName part = {}) const {
        return text_style(control, part, control.states());
    }
    TextBox text_style(const Control &control, StyleName part, StateMask states) const;

private:
    struct State {
        Transform transform;
        float opacity = 1.0f;
    };
    basic::Rect window(Rect r) const noexcept;
    void fill_window(Rect r, const Gradient &colors, float radius);    // (in the window)
    basic::Rect sharp(Rect r, float radius) const noexcept;
    basic::Vec2 window(Vec2 p) const noexcept;
    Color faded(Color c) const noexcept;

    friend void paint(Control &, Painter &);

    DrawList &list_;
    Fonts &fonts_;
    float scale_;
    State now_;
    Vector<State> saved_;
    Vector<Vec2> points_;
};

/* Draws a root and what is inside it, as of the last layout, with the painter in the space of
   the root's window. */
void paint(Control &root, Painter &painter);

/* How big a control's text is, for ControlDelegate::content_size: as Painter::text draws it.
   `width`: what it wraps at (none: nothing wraps). */
Vec2 text_size(const Fonts &fonts, std::string_view text, const TextBox &how, std::optional<float> width = {});

}  // namespace finlet

#endif
