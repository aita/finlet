#include "finlet/paint.hpp"

#include <utility>
#include <algorithm>
#include <cmath>

#include "finlet/curve.hpp"
#include "finlet/scroll.hpp"

namespace finlet {

void Painter::save() { saved_.push_back(now_); }
void Painter::restore() noexcept {
    if (saved_.empty()) return;
    now_ = saved_.back();
    saved_.pop_back();
}
void Painter::translate(Vec2 by) noexcept {
    now_.transform.x += static_cast<float>(by.x) * now_.transform.scale;
    now_.transform.y += static_cast<float>(by.y) * now_.transform.scale;
}
void Painter::zoom(float scale) noexcept { now_.transform.scale *= scale; }
void Painter::fade(float opacity) noexcept { now_.opacity *= std::clamp(opacity, 0.0f, 1.0f); }

basic::Vec2 Painter::window(Vec2 p) const noexcept {
    const Transform &t = now_.transform;
    return {t.x + static_cast<float>(p.x) * t.scale, t.y + static_cast<float>(p.y) * t.scale};
}
basic::Rect Painter::window(Rect r) const noexcept {
    const Transform &t = now_.transform;
    return {t.x + static_cast<float>(r.x) * t.scale, t.y + static_cast<float>(r.y) * t.scale,
            static_cast<float>(r.w) * t.scale, static_cast<float>(r.h) * t.scale};
}
Color Painter::faded(Color c) const noexcept {
    if (now_.opacity >= 1.0f) return c;
    auto b = as<basic::Color>(c);
    b.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(b.a) * now_.opacity));
    return as<Color>(b);
}

/* On whole pixels of the screen, so that its sides are sharp: at least one of them wide and high.
   (Not a circle, which would change its shape as it moves.) */
basic::Rect Painter::sharp(Rect r_, float radius) const noexcept {
    const basic::Rect r = window(r_);
    if (is_empty(r) || !(scale_ > 0.0f) || !(r.w < 1.0e6f && r.h < 1.0e6f)) return r;
    if (radius > 0.0f && std::fabs(r.w - r.h) < 0.01f && radius * now_.transform.scale * 2.0f >= r.w - 0.01f) return r;
    auto on = [&](float v) { return std::round(v * scale_) / scale_; };
    // (A thin one is as thick wherever it is.)
    auto along = [&](float from, float size) {
        const float wide = size * scale_ < 4.0f ? on(size) : on(from + size) - on(from);
        return std::max(wide, 1.0f / scale_);
    };
    return {on(r.x), on(r.y), along(r.x, r.w), along(r.y, r.h)};
}

void Painter::fill_rect(Rect r, Color c, float radius) {
    list_.fill_rounded_rect(as<Rect>(sharp(r, radius)), radius * now_.transform.scale, faded(c));
}
void Painter::stroke_rect(Rect r, float width, Color c, float radius) {
    float k = now_.transform.scale, line = width * k;
    if (scale_ > 0.0f && line > 0.0f) line = std::max(std::round(line * scale_), 1.0f) / scale_;
    list_.stroke_rounded_rect(as<Rect>(sharp(r, radius)), radius * k, line, faded(c));
}
void Painter::line(Vec2 a, Vec2 b, float width, Color c) {
    list_.line(as<Vec2>(window(a)), as<Vec2>(window(b)), width * now_.transform.scale, faded(c));
}
void Painter::polyline(std::span<const Vec2> points, float width, Color c, bool closed) {
    points_.clear();
    for (const Vec2 &p : points) points_.push_back(as<Vec2>(window(p)));
    list_.polyline(points_, width * now_.transform.scale, faded(c), closed);
}
void Painter::curve(Vec2 a, Vec2 b, Vec2 c, Vec2 d, float width, Color color) {
    // (Made in the window, so that it stays smooth when it is zoomed.)
    list_.polyline(bezier(as<Vec2>(window(a)), as<Vec2>(window(b)), as<Vec2>(window(c)), as<Vec2>(window(d))),
                   width * now_.transform.scale, faded(color));
}
void Painter::smooth_line(std::span<const Vec2> points, float width, Color c, bool closed) {
    points_.clear();
    for (const Vec2 &p : points) points_.push_back(as<Vec2>(window(p)));
    list_.polyline(smooth_curve(points_, closed), width * now_.transform.scale, faded(c), closed);
}
void Painter::fill_convex(std::span<const Vec2> points, Color c) {
    points_.clear();
    for (const Vec2 &p : points) points_.push_back(as<Vec2>(window(p)));
    list_.fill_convex(points_, faded(c));
}
void Painter::fill_circle(Vec2 centre, float radius, Color c) {
    auto p = as<basic::Vec2>(centre);
    fill_rect(rect(p.x - radius, p.y - radius, 2.0f * radius, 2.0f * radius), c, radius);
}
void Painter::stroke_circle(Vec2 centre, float radius, float width, Color c) {
    auto p = as<basic::Vec2>(centre);
    stroke_rect(rect(p.x - radius, p.y - radius, 2.0f * radius, 2.0f * radius), width, c, radius);
}
void Painter::image(Rect r, TextureId texture, Vec2 uv0, Vec2 uv1, Color c) {
    list_.image(as<Rect>(window(r)), texture, uv0, uv1, faded(c));
}

void Painter::nine_slice(Rect r_, const NineSlice &slice) {
    auto r = as<basic::Rect>(r_);
    auto size = as<basic::Vec2>(slice.size);
    if (is_empty(r) || !(size.x > 0.0f) || !(size.y > 0.0f)) return;
    auto uv0 = as<basic::Vec2>(slice.uv0), uv1 = as<basic::Vec2>(slice.uv1);
    float l = static_cast<float>(slice.insets.left), t = static_cast<float>(slice.insets.top);
    float rr = static_cast<float>(slice.insets.right), b = static_cast<float>(slice.insets.bottom);
    // Borders that do not fit shrink together.
    float kx = l + rr > r.w ? r.w / (l + rr) : 1.0f, ky = t + b > r.h ? r.h / (t + b) : 1.0f;
    const float x[4] = {r.x, r.x + l * kx, right(r) - rr * kx, right(r)};
    const float y[4] = {r.y, r.y + t * ky, bottom(r) - b * ky, bottom(r)};
    const float u[4] = {0.0f, l / size.x, 1.0f - rr / size.x, 1.0f};
    const float v[4] = {0.0f, t / size.y, 1.0f - b / size.y, 1.0f};
    auto uv = [&](int i, int j) {
        return vec2(uv0.x + (uv1.x - uv0.x) * u[i], uv0.y + (uv1.y - uv0.y) * v[j]);
    };
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            image(rect(x[i], y[j], x[i + 1] - x[i], y[j + 1] - y[j]), slice.texture, uv(i, j), uv(i + 1, j + 1));
}

void Painter::background(Rect r, const StyleValue &value, float radius) {
    if (const Color *c = std::get_if<Color>(&value)) {
        if (as<basic::Color>(*c).a > 0) fill_rect(r, *c, radius);
    } else if (const NineSlice *n = std::get_if<NineSlice>(&value)) {
        nine_slice(r, *n);
    } else if (const Gradient *g = std::get_if<Gradient>(&value)) {
        fill_rect(r, *g, radius);
    }
}

void Painter::fill_window(Rect r, const Gradient &g, float radius) {
    const DrawList::Mark since = list_.mark();
    list_.fill_rounded_rect(r, radius, rgba8(255, 255, 255));
    Color colors[Gradient::most];
    for (std::size_t i = 0; i < g.count; ++i) colors[i] = faded(g.colors[i]);
    const auto b = as<basic::Rect>(r);
    const auto at = [&b](Vec2 p) {
        const auto q = as<basic::Vec2>(p);
        return vec2(b.x + q.x * b.w, b.y + q.y * b.h);
    };
    list_.shade(since, at(g.from), at(g.to), {colors, g.count}, {g.at, g.count});
}
void Painter::fill_rect(Rect r, const Gradient &g, float radius) {
    fill_window(as<Rect>(sharp(r, radius)), g, radius * now_.transform.scale);
}
void Painter::shadow(Rect r_, const Shadow &s, float radius) {
    if (as<basic::Color>(s.color).a == 0) return;
    const auto r = as<basic::Rect>(r_);
    const auto by = as<basic::Vec2>(s.offset);
    const Rect at = rect(r.x + by.x - s.spread, r.y + by.y - s.spread, r.w + 2.0f * s.spread, r.h + 2.0f * s.spread);
    const float k = now_.transform.scale;
    list_.shadow(as<Rect>(window(at)), (radius > 0.0f ? std::max(radius + s.spread, 0.0f) : 0.0f) * k, s.blur * k, faded(s.color));
}

float Painter::text(FontId font, float size, std::string_view text, Vec2 baseline, Color c) {
    const Transform &t = now_.transform;
    float end = fonts_.draw(list_, font, size, text, as<Vec2>(window(baseline)), faded(c), t.scale, scale_);
    return (end - t.x) / t.scale;
}

namespace {

TextLimits limits(basic::Rect r, const TextBox &how) noexcept {
    TextLimits l;
    if (how.wrap) l.wrap = std::max(r.w, 1.0f);
    if (how.overflow == TextOverflow::ellipsis) {
        l.width = std::max(r.w, 1.0f);
        l.height = r.h;
    }
    return l;
}

}  // namespace

void Painter::text(std::string_view text, Rect r, const TextBox &how) {
    if (text.empty()) return;
    TextLines lines;
    fonts_.lay_out(how.font, how.size, text, limits(as<basic::Rect>(r), how), lines);
    bool clip = how.overflow == TextOverflow::clip;
    if (clip) push_clip(r);
    fonts_.draw(list_, how.font, how.size, text, lines, as<Rect>(window(r)), how.x, how.y, faded(how.color),
                now_.transform.scale, scale_);
    if (clip) pop_clip();
}

void Painter::box(const Control &control, Rect r, StyleName part, StateMask states) {
    const auto number = [&](StyleName name) {
        const StyleValue v = control.value_now(name, part, states);
        const float *n = std::get_if<float>(&v);
        return n ? *n : 0.0f;
    };
    const float radius = number(style::radius), width = number(style::border_width);
    const std::optional<Color> line = width > 0.0f ? control.color_now(style::border_color, part, states) : std::nullopt;
    const StyleValue shade = control.value_now(style::shadow, part, states), fill = control.value_now(style::background, part, states);
    if (const Shadow *s = std::get_if<Shadow>(&shade)) shadow(r, *s, radius);
    if (!std::holds_alternative<std::monostate>(fill)) {
        // (Under a border that hides it, not out to its edge, where it would shine through.)
        const bool under = line && radius > 0.0f && as<basic::Color>(*line).a == 255 && !std::holds_alternative<NineSlice>(fill);
        const float in = under ? width * 0.5f : 0.0f;
        auto q = as<basic::Rect>(r);
        if (in > 0.0f && q.w > 2.0f * width && q.h > 2.0f * width) {
            const basic::Rect s = sharp(r, radius);    // in the window
            const float k = now_.transform.scale, by = in * k;
            const Rect inner = rect(s.x + by, s.y + by, s.w - 2.0f * by, s.h - 2.0f * by);
            const float round = std::max(radius - in, 0.0f) * k;
            if (const Gradient *g = std::get_if<Gradient>(&fill)) fill_window(inner, *g, round);
            else list_.fill_rounded_rect(inner, round, faded(std::get<Color>(fill)));
        } else {
            background(r, fill, radius);
        }
    }
    if (line) stroke_rect(r, width, *line, radius);
}

void Painter::focus_ring(const Control &control, Rect r_) {
    if (!(control.states() & state::focus_visible)) return;
    float width = control.style(style::border_width, style::focus_ring).value_or(0.0f);
    const Color *c = control.style(style::border_color, style::focus_ring).get<Color>();
    if (!(width > 0.0f) || !c) return;
    float radius = control.style(style::radius).value_or(0.0f);
    auto r = as<basic::Rect>(r_);
    stroke_rect(rect(r.x - width, r.y - width, r.w + 2.0f * width, r.h + 2.0f * width), width, *c,
                radius > 0.0f ? radius + width : 0.0f);
}

TextBox Painter::text_style(const Control &control, StyleName part, StateMask states) const {
    // (A part without its own has the control's.)
    auto find = [&](StyleName name) {
        StyleResult r = control.style(name, part, states);
        return r || part.none() ? r : control.style(name, {}, states);
    };
    TextBox t;
    t.font = fonts_.find(find(style::font).value_or(FontRef{}));
    t.size = find(style::text_size).value_or(16.0f);
    const bool own = part.none() || control.style(style::text_color, part, states);
    t.color = control.color_now(style::text_color, own ? part : StyleName{}, states).value_or(t.color);
    return t;
}

Vec2 text_size(const Fonts &fonts, std::string_view text, const TextBox &how, std::optional<float> width) {
    TextLimits l;
    if (how.wrap && width) l.wrap = std::max(*width, 1.0f);
    TextLines lines;
    fonts.lay_out(how.font, how.size, text, l, lines);
    return lines.size;
}

// ---- the tree ----

namespace {

void paint_control(Control &c, Painter &p) {
    if (!c.visible() || c.opacity() <= 0.0f) return;
    c.being_drawn();
    auto r = as<basic::Rect>(c.rect());
    p.save();
    auto pivot = as<basic::Vec2>(c.pivot());
    float s = c.scale();
    const auto shift = as<basic::Vec2>(c.shift());
    p.translate(vec2(r.x + shift.x + (1.0f - s) * pivot.x * r.w, r.y + shift.y + (1.0f - s) * pivot.y * r.h));
    p.zoom(s);
    p.fade(c.opacity());
    const Rect own = rect(0.0f, 0.0f, r.w, r.h);

    Vector<Control *> kids;
    std::size_t behind = c.paint_order(kids);
    auto inside = [&](std::size_t from, std::size_t to) {
        if (from == to) return;
        if (c.clips()) p.push_clip(own);
        if (!is_empty(p.list().clip()))
            for (std::size_t i = from; i < to; ++i) paint_control(*kids[i], p);
        if (c.clips()) p.pop_clip();
    };
    inside(0, behind);
    if (ControlDelegate *d = c.delegate()) {
        d->draw(c, p);
    } else {
        p.box(c, own);
        p.focus_ring(c, own);
    }
    inside(behind, kids.size());
    if (ControlDelegate *d = c.delegate()) d->draw_over(c, p);
    p.restore();
}

}  // namespace

void paint(Control &root, Painter &painter) {
    // A draw must not change the tree under this walk: refused as in a layout.
    Tree &tree = root.tree();
    const bool painting = std::exchange(tree.painting_, true);
    Transform t = root.root_transform();
    painter.save();
    painter.translate(vec2(t.x, t.y));
    painter.zoom(t.scale);
    paint_control(root, painter);
    painter.restore();
    tree.painting_ = painting;
}

void ControlDelegate::draw(Control &control, Painter &painter) {
    auto r = as<basic::Rect>(control.rect());
    const Rect own = rect(0.0f, 0.0f, r.w, r.h);
    painter.box(control, own);
    painter.focus_ring(control, own);
}
void ControlDelegate::draw_over(Control &, Painter &) {}

void ScrollDelegate::draw_over(Control &scroll, Painter &painter) {
    const Styles &names = *scroll.tree().styles();
    StyleName track = names.find("track"), bar = names.find("bar");
    for (Direction axis : {Direction::column, Direction::row}) {
        std::optional<ScrollBar> b = this->bar(scroll, axis);
        if (!b) continue;
        for (auto [part, r] : {std::pair{track, b->track}, std::pair{bar, b->thumb}}) {
            if (!names.is_part(part)) continue;
            auto box = as<basic::Rect>(r);
            StyleResult back = scroll.style(style::background, part);
            float radius = scroll.style(style::radius, part).value_or(std::min(box.w, box.h) * 0.5f);
            if (back) painter.background(r, *back.value, radius);
        }
    }
}

}  // namespace finlet
