#include "finlet/scroll.hpp"

#include <algorithm>
#include <cmath>

namespace finlet {

namespace {

float along(Vec2 v, Direction axis) noexcept { return static_cast<float>(axis == Direction::row ? v.x : v.y); }

float positive(float v) noexcept { return v > 0.0f ? v : 0.0f; }

bool in(Rect r, Vec2 p) noexcept { return p.x >= r.x && p.y >= r.y && p.x <= r.x + r.w && p.y <= r.y + r.h; }

}  // namespace

ScrollStyle ScrollDelegate::style(Control &scroll) {
    ScrollStyle s;
    s.bar_width = scroll.style(style::bar_width).value_or(s.bar_width);
    return s;
}

// ---- the bars ----

std::optional<ScrollBar> ScrollDelegate::bar(Control &scroll, Direction axis) {
    const float most = along(scroll.max_scroll(), axis);
    const float contents = along(scroll.contents_size(), axis);
    if (!(most > 0.0f && contents > 0.0f)) return std::nullopt;
    const float width = positive(style(scroll).bar_width);
    const float view = along(scroll.view_size(), axis);
    const float thumb = std::min(view, std::max(width * 2.0f, view * view / contents));
    const float at = (view - thumb) * along(scroll.scroll_offset(), axis) / most;
    const Rect all = scroll.rect(), in = scroll.content_rect();
    const float w = static_cast<float>(all.w), h = static_cast<float>(all.h);
    const float x = static_cast<float>(in.x), y = static_cast<float>(in.y);
    if (axis == Direction::row)
        return ScrollBar{rect(x, h - width, view, width), rect(x + at, h - width, thumb, width)};
    return ScrollBar{rect(w - width, y, width, view), rect(w - width, y + at, width, thumb)};
}

std::optional<Direction> ScrollDelegate::bar_at(Control &scroll, Vec2 p) {
    if (!(style(scroll).bar_width > 0.0f)) return std::nullopt;
    for (Direction axis : {Direction::column, Direction::row})
        if (const std::optional<ScrollBar> b = bar(scroll, axis); b && in(b->track, p)) return axis;
    return std::nullopt;
}

std::optional<Direction> ScrollDelegate::dragged_bar(const Control &scroll) const noexcept {
    for (const Grab &g : grabs_)
        if (g.scroll == scroll.id() && g.mode == Mode::thumb) return g.axis;
    return std::nullopt;
}

float ScrollDelegate::page(Control &scroll, Direction axis) {
    const float view = along(scroll.view_size(), axis);
    return positive(view - std::min(positive(style(scroll).step), view / 4.0f));
}

bool ScrollDelegate::move_by(Control &scroll, Direction axis, float by) {
    const Vec2 at = scroll.scroll_offset();
    const float x = static_cast<float>(at.x), y = static_cast<float>(at.y);
    return scroll.scroll_to(axis == Direction::row ? vec2(x + by, y) : vec2(x, y + by));
}

// ---- what pointers hold ----

ScrollDelegate::Grab *ScrollDelegate::find(ControlId scroll, std::uint64_t pointer) noexcept {
    for (Grab &g : grabs_)
        if (g.scroll == scroll && g.pointer == pointer) return &g;
    return nullptr;
}

void ScrollDelegate::drop(ControlId scroll, std::uint64_t pointer) {
    std::erase_if(grabs_, [&](const Grab &g) { return g.scroll == scroll && g.pointer == pointer; });
}

void ScrollDelegate::grab(Control &scroll, std::uint64_t pointer, Mode mode, Direction axis) {
    // (A pointer holds one scroll at a time.)
    std::erase_if(grabs_, [&](const Grab &g) { return g.pointer == pointer; });
    grabs_.push_back({scroll.id(), pointer, mode, axis, as<basic::Vec2>(scroll.scroll_offset())});
}

/* Of the scrolls that a press on `target` is inside, the one that a drag by `by` moves. */
Control *ScrollDelegate::owner(Control &target, Vec2 by) noexcept {
    const Direction axis = std::fabs(static_cast<float>(by.y)) >= std::fabs(static_cast<float>(by.x))
                               ? Direction::column
                               : Direction::row;
    const float d = along(by, axis);
    Control *outermost = nullptr;
    for (Control *c = &target; c; c = c->parent()) {
        if (c->kind() != LayoutKind::scroll || c->disabled()) continue;
        const float at = along(c->scroll_offset(), axis), most = along(c->max_scroll(), axis);
        if (!(most > 0.0f)) continue;
        if (d > 0.0f ? at > 0.0f : at < most) return c;   // the contents follow the pointer
        outermost = c;
    }
    return outermost;
}

// ---- events ----

bool ScrollDelegate::wheel(Control &scroll, const ControlEvent &e) {
    float dx = static_cast<float>(e.delta.x), dy = static_cast<float>(e.delta.y);
    if (std::isnan(dx) || std::isnan(dy)) return false;
    if (dx == 0.0f && scroll.scrolls_x() && (!scroll.scrolls_y() || (e.mods & mod_shift))) {
        dx = -dy;   // (positive: right, but up)
        dy = 0.0f;
    }
    const Vec2 most = scroll.max_scroll(), at = scroll.scroll_offset();
    const float step = style(scroll).step;
    const bool x = dx != 0.0f && most.x > 0, y = dy != 0.0f && most.y > 0;
    if (!x && !y) return false;
    scroll.scroll_to(vec2(static_cast<float>(at.x) + (x ? dx * step : 0.0f),
                          static_cast<float>(at.y) - (y ? dy * step : 0.0f)));
    return true;
}

/* Whether the contents moved: at their edge, the scroll around it may have the key. */
bool ScrollDelegate::key(Control &scroll, const ControlEvent &e) {
    if (e.mods & (mod_shift | mod_ctrl | mod_alt | mod_super)) return false;
    const Direction axis = scroll.scrolls_x() && !scroll.scrolls_y() ? Direction::row : Direction::column;
    const float most = along(scroll.max_scroll(), axis);
    switch (e.key) {
    case Key::page_up: return move_by(scroll, axis, -page(scroll, axis));
    case Key::page_down: return move_by(scroll, axis, page(scroll, axis));
    case Key::home: return move_by(scroll, axis, -most);
    case Key::end: return move_by(scroll, axis, most);
    default: return false;
    }
}

bool ScrollDelegate::press(Control &scroll, const ControlEvent &e) {
    const std::optional<Direction> axis = bar_at(scroll, e.pos);
    if (!axis) {
        grab(scroll, e.pointer, Mode::view);
        return true;
    }
    const Rect thumb = bar(scroll, *axis)->thumb;
    if (in(thumb, e.pos)) {
        grab(scroll, e.pointer, Mode::thumb, *axis);
        return true;
    }
    grab(scroll, e.pointer, Mode::track, *axis);
    const Vec2 start = vec2(static_cast<float>(thumb.x), static_cast<float>(thumb.y));
    const bool after = along(e.pos, *axis) > along(start, *axis);
    move_by(scroll, *axis, after ? page(scroll, *axis) : -page(scroll, *axis));
    return true;
}

bool ScrollDelegate::drag_start(Control &scroll, const ControlEvent &e) {
    // A finger's drag is taken on the way down, ahead of the control pressed.
    if (e.phase == Phase::capture && e.pointer_kind != PointerKind::touch) return false;
    const Grab *held = find(e.target, e.pointer);
    if (held && held->mode != Mode::view) return e.phase == Phase::target;   // a bar keeps its drag
    Control *target = scroll.tree().get(e.target);
    if (!target) return false;
    Control *mover = owner(*target, vec2(static_cast<float>(e.pos.x) - static_cast<float>(e.start.x),
                                         static_cast<float>(e.pos.y) - static_cast<float>(e.start.y)));
    if (e.phase == Phase::target) {
        if (!held) return false;
        if (!mover || mover == &scroll) return true;
        drop(scroll.id(), e.pointer);   // it cannot move that way: one around it takes the drag
        return false;
    }
    if (mover != &scroll) return false;
    grab(scroll, e.pointer, Mode::view);
    return true;
}

bool ScrollDelegate::drag(Control &scroll, const ControlEvent &e) {
    const Grab *g = find(scroll.id(), e.pointer);
    if (!g) return false;
    const float dx = static_cast<float>(e.pos.x) - static_cast<float>(e.start.x);
    const float dy = static_cast<float>(e.pos.y) - static_cast<float>(e.start.y);
    basic::Vec2 to = g->offset;
    if (g->mode == Mode::view) {
        to = {to.x - dx, to.y - dy};
    } else if (g->mode == Mode::thumb) {
        const std::optional<ScrollBar> b = bar(scroll, g->axis);
        if (!b) return true;
        const bool row = g->axis == Direction::row;
        const float room = static_cast<float>(row ? b->track.w - b->thumb.w : b->track.h - b->thumb.h);
        if (!(room > 0.0f)) return true;
        const float most = along(scroll.max_scroll(), g->axis);
        (row ? to.x : to.y) += (row ? dx : dy) * most / room;
    } else {
        return true;
    }
    scroll.scroll_to(as<Vec2>(to));
    return true;
}

bool ScrollDelegate::event(Control &scroll, const ControlEvent &e) {
    if (e.kind == ControlEventKind::wheel) return e.phase != Phase::capture && wheel(scroll, e);
    if (e.kind == ControlEventKind::key) return e.phase != Phase::capture && key(scroll, e);
    if (e.button != PointerButton::left) return false;
    const bool target = e.phase == Phase::target;
    switch (e.kind) {
    case ControlEventKind::down: return target && press(scroll, e);
    case ControlEventKind::drag_start: return drag_start(scroll, e);
    case ControlEventKind::drag: return target && drag(scroll, e);
    case ControlEventKind::up:
    case ControlEventKind::cancel:
        if (!target) return false;
        drop(scroll.id(), e.pointer);
        return true;
    default: return false;
    }
}

void ScrollDelegate::destroyed(Control &scroll) {
    std::erase_if(grabs_, [&](const Grab &g) { return g.scroll == scroll.id(); });
}

}  // namespace finlet
