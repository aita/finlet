#include "finlet/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "finlet/form.hpp"

namespace finlet {

namespace {

constexpr float line_width = 1.0f;

bool left_press(const ControlEvent &e) noexcept {
    return (e.kind == ControlEventKind::down || e.kind == ControlEventKind::up) && e.button == PointerButton::left;
}
/* What presses a button. */
bool pressed(const ControlEvent &e) noexcept {
    return (e.kind == ControlEventKind::click && e.button == PointerButton::left) || e.kind == ControlEventKind::confirm;
}
float box_size(float text) noexcept { return std::nearbyint(text * 1.15f); }
Vec2 size_of(const Widget &w, std::string_view text, const TextBox &look) { return text_size(w.ui().fonts(), text, look); }

TextBox shortened(TextBox t) noexcept {
    t.overflow = TextOverflow::ellipsis;
    return t;
}
constexpr const char *side_names[] = {"left", "right", "up", "down"};
constexpr const char *align_names[] = {"left", "center", "right"};
constexpr const char *valign_names[] = {"top", "center", "bottom"};
constexpr const char *overflow_names[] = {"visible", "clip", "ellipsis"};
constexpr const char *fit_names[] = {"contain", "cover", "stretch", "none"};

/* The style's border of a part whose shape the widget decides. */
void draw_edge(const Widget &w, Painter &p, std::string_view part, Rect r, float radius) {
    if (const float line = w.number("border_width", 0.0f, part); line > 0.0f)
        p.stroke_rect(r, line, w.color("border_color", rgba8(0, 0, 0, 0), part), radius);
}
/* The style's part "knob", round. */
void draw_knob(const Widget &w, Painter &p, Vec2 at, float radius) {
    p.fill_circle(at, radius, w.color("background", rgba8(255, 255, 255), "knob"));
    if (const float line = w.number("border_width", 0.0f, "knob"); line > 0.0f)
        p.stroke_circle(at, radius, line, w.color("border_color", rgba8(0, 0, 0, 0), "knob"));
}
/* A text beside a mark `box` wide. */
Vec2 beside(const Widget &w, std::string_view text, const TextBox &look, basic::Vec2 box) {
    if (text.empty()) return vec2(box.x, box.y);
    const auto s = as<basic::Vec2>(size_of(w, text, look));
    return vec2(box.x + w.number("gap", 8.0f) + s.x, std::max(s.y, box.y));
}
void text_beside(const Widget &w, Painter &p, std::string_view text, const TextBox &look, basic::Rect in, float box) {
    if (text.empty()) return;
    const float at = in.x + box + w.number("gap", 8.0f);
    p.text(text, rect(at, in.y, std::max(0.0f, in.x + in.w - at), in.h), look);
}

}  // namespace

void draw_arrow(Painter &p, Side direction, Vec2 centre, float r, Color color) {
    const auto c = as<basic::Vec2>(centre);
    const float s = r * 0.6f;
    Vec2 points[3];
    switch (direction) {
    case Side::left: points[0] = vec2(c.x + s, c.y - r), points[1] = vec2(c.x + s, c.y + r), points[2] = vec2(c.x - s, c.y); break;
    case Side::up: points[0] = vec2(c.x - r, c.y + s), points[1] = vec2(c.x, c.y - s), points[2] = vec2(c.x + r, c.y + s); break;
    case Side::down: points[0] = vec2(c.x - r, c.y - s), points[1] = vec2(c.x + r, c.y - s), points[2] = vec2(c.x, c.y + s); break;
    case Side::right: points[0] = vec2(c.x - s, c.y - r), points[1] = vec2(c.x + s, c.y), points[2] = vec2(c.x - s, c.y + r); break;
    }
    p.fill_convex(points, color);
}
void draw_cross(Painter &p, Vec2 centre, float r, Color color) {
    const auto c = as<basic::Vec2>(centre);
    p.line(vec2(c.x - r, c.y - r), vec2(c.x + r, c.y + r), 1.4f, color);
    p.line(vec2(c.x + r, c.y - r), vec2(c.x - r, c.y + r), 1.4f, color);
}
double snapped(double value, double min, double max, double step) noexcept {
    if (step > 0.0) value = min + std::nearbyint((value - min) / step) * step;
    return std::min(std::max(value, min), max);
}

// ---- text ----

Label::Label(Ui &ui, std::string_view text) : Is(ui, LayoutKind::place, "Label"), text_(text) {
    control().set_takes_pointer(false);
}
void Label::set_text(std::string_view text) {
    if (text_ == text) return;
    text_ = text;
    mark();
}
void Label::set_wrap(bool on) {
    wrap_ = on;
    mark();
}
void Label::set_overflow(TextOverflow v) {
    overflow_ = v;
    mark();
}
Vec2 Label::measure(std::optional<float> width) {
    TextBox how = look();
    if (wrap_) {
        // (It asks for no width of its own, or it would never have to wrap.)
        how.wrap = true;
        return vec2(0.0f, finlet::as<basic::Vec2>(text_size(ui().fonts(), text_, how, width)).y);
    }
    const auto s = finlet::as<basic::Vec2>(size_of(*this, text_, how));
    return vec2(overflow_ == TextOverflow::ellipsis ? 0.0f : s.x, s.y);
}
void Label::paint(Painter &p) {
    Widget::paint(p);
    TextBox how = look();
    how.x = align;
    how.y = valign;
    how.wrap = wrap_;
    how.overflow = overflow_;
    p.text(text_, control().content_rect(), how);
}
void Label::describe(Fields &f) {
    f.text("text", text_);
    f.choice("align", align, align_names);
    f.choice("valign", valign, valign_names);
    f.flag("wrap", wrap_);
    f.choice("overflow", overflow_, overflow_names);
    mark();
}

Bullet::Bullet(Ui &ui, std::string_view text) : Is(ui, text) {
    set_type("Bullet");
    control().set_padding(edges(18.0f, 0.0f, 0.0f, 0.0f));
}
void Bullet::paint(Painter &p) {
    Label::paint(p);
    const TextBox how = look();
    p.fill_circle(vec2(8.0f, inner().y + how.size * 0.6f), how.size * 0.16f, how.color);
}

// ---- buttons ----

Button::Button(Ui &ui, std::string_view text, std::function<void()> pressed)
    : Is(ui, LayoutKind::place, "Button"), on_press(std::move(pressed)), text_(text) {
    control().set_focusable(true);
}
void Button::set_text(std::string_view text) {
    if (text_ == text) return;
    text_ = text;
    mark();
}
void Button::set_checked(bool on) {
    checked_ = on;
    set_state("checked", on);
}
Vec2 Button::measure(std::optional<float>) {
    const TextBox how = look();
    const auto s = finlet::as<basic::Vec2>(size_of(*this, text_, how));
    return vec2(s.x, std::max(s.y, line_height(how)));
}
bool Button::on_event(const ControlEvent &e) {
    if (!pressed(e)) return left_press(e);
    press();
    return true;
}
void Button::paint(Painter &p) {
    Widget::paint(p);
    TextBox how = shortened(look());
    how.x = TextAlign::center;
    p.text(text_, control().content_rect(), how);
}
void Button::describe(Fields &f) {
    f.text("text", text_);
    f.flag("checked", checked_);
    if (f.reading()) set_checked(checked_);
    mark();
}

Link::Link(Ui &ui, std::string_view text, std::string_view to) : Is(ui, text), url(to) {
    set_type("Link");
    control().set_cursor(Cursor::pointer);
}
void Link::press() {
    if (!on_press && !url.empty() && ui().platform()) ui().platform()->open_url(url);
    Button::press();
}
void Link::paint(Painter &p) {
    Widget::paint(p);
    const TextBox how = shortened(look());
    p.text(text(), control().content_rect(), how);
    if (control().states() & state::hover) {
        const basic::Rect in = inner();
        const auto s = finlet::as<basic::Vec2>(size_of(*this, text(), how));
        p.fill_rect(rect(in.x, in.y + (in.h + s.y) * 0.5f, std::min(s.x, in.w), line_width), how.color);
    }
}
void Link::describe(Fields &f) {
    Button::describe(f);
    f.text("url", url);
}

Selectable::Selectable(Ui &ui, std::string_view text, bool checked) : Is(ui, text) {
    set_type("Selectable");
    set_checked(checked);
}
void Selectable::press() {
    set_checked(!checked());
    call(on_change, checked());
    Button::press();
}
void Selectable::paint(Painter &p) {
    Widget::paint(p);
    p.text(text(), control().content_rect(), shortened(look()));
}

ArrowButton::ArrowButton(Ui &ui, Side to, std::function<void()> pressed)
    : Is(ui, std::string_view(), std::move(pressed)), direction(to) {
    control().set_classes("arrow");
}
Vec2 ArrowButton::measure(std::optional<float>) {
    const float h = line_height(look());
    return vec2(h, h);
}
void ArrowButton::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    const TextBox how = look();
    draw_arrow(p, direction, vec2(in.x + in.w * 0.5f, in.y + in.h * 0.5f), how.size * 0.3f, how.color);
}
void ArrowButton::describe(Fields &f) {
    if (f.single()) Button::describe(f);    // (a file does not have those)
    f.choice("direction", direction, side_names);
}

// ---- on or off ----

Edited::Edited(Ui &ui, std::string_view style_type, LayoutKind layout) : Is(ui, layout, style_type) {
    control().set_focusable(true);
}
void Edited::begin_edit() {
    if (std::exchange(editing_, true)) return;
    call(on_edit_begin);
}
void Edited::end_edit() {
    if (std::exchange(editing_, false)) call(on_edit_end);
}

Checkbox::Checkbox(Ui &ui, std::string_view text, bool checked) : Is(ui, "Checkbox"), text_(text) { set_checked(checked); }
void Checkbox::set_text(std::string_view text) {
    if (text_ == text) return;
    text_ = text;
    mark();
}
void Checkbox::set_checked(bool on) {
    checked_ = on;
    set_state("checked", on);
}
void Checkbox::set_mixed(bool on) {
    mixed_ = on;
    set_state("mixed", on);
}
void Checkbox::toggle() {
    begin_edit();
    set_checked(mixed_ || !checked_);
    if (mixed_) set_mixed(false);
    call(on_change, checked_);
    end_edit();
}
Vec2 Checkbox::measure(std::optional<float>) {
    const TextBox how = look();
    const float box = box_size(how.size);
    return beside(*this, text_, how, {box, box});
}
bool Checkbox::on_event(const ControlEvent &e) {
    if (!pressed(e)) return left_press(e);
    toggle();
    return true;
}
void Checkbox::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    const TextBox how = look();
    const float box = box_size(how.size), x = in.x, y = in.y + (in.h - box) * 0.5f;
    p.box(control(), rect(x, y, box, box), style_name("box"));
    const Color mark = color("border_color", rgba8(255, 255, 255), "mark");
    if (mixed_) {
        p.fill_rect(rect(x + box * 0.25f, y + box * 0.44f, box * 0.5f, std::max(2.0f, box * 0.12f)), mark);
    } else if (checked_) {
        const Vec2 points[] = {vec2(x + box * 0.24f, y + box * 0.52f), vec2(x + box * 0.43f, y + box * 0.71f),
                               vec2(x + box * 0.77f, y + box * 0.31f)};
        p.polyline(points, std::max(1.5f, box * 0.12f), mark);
    }
    text_beside(*this, p, text_, how, in, box);
}
void Checkbox::describe(Fields &f) {
    f.text("text", text_);
    f.flag("checked", checked_);
    f.flag("mixed", mixed_);
    if (f.reading()) {
        set_checked(checked_);
        set_mixed(mixed_);
    }
    mark();
}

namespace {
basic::Vec2 track_of(float text) noexcept {
    const float h = std::nearbyint(text * 1.2f);
    return {std::nearbyint(h * 1.8f), h};
}
}  // namespace

Toggle::Toggle(Ui &ui, std::string_view text, bool on) : Is(ui, text, on), place_(on ? 1.0 : 0.0) { set_type("Toggle"); }
Vec2 Toggle::measure(std::optional<float>) {
    const TextBox how = look();
    return beside(*this, text(), how, track_of(how.size));
}
void Toggle::paint(Painter &p) {
    Widget::paint(p);
    const TextBox how = look();
    const basic::Vec2 track = track_of(how.size);
    const basic::Rect in = inner();
    const float top = in.y + (in.h - track.y) * 0.5f;
    if (const double goal = checked() ? 1.0 : 0.0; place_ != goal) {
        const double ease = number("ease", 0.12f), now = ui().now();
        const double step = ease <= 0.0 ? 1.0 : last_ >= 0.0 ? (now - last_) / ease : 0.0;
        place_ = goal > place_ ? std::min(goal, place_ + step) : std::max(goal, place_ - step);
        last_ = place_ != goal ? now : -1.0;
        ui().animate();
    }
    const Rect r = rect(in.x, top, track.x, track.y);
    painted_ = true;
    p.fill_rect(r, color("background", rgba8(0, 0, 0, 0), "track"), track.y * 0.5f);
    draw_edge(*this, p, "track", r, track.y * 0.5f);
    const float knob = track.y * 0.5f - 2.0f;
    p.fill_circle(vec2(in.x + 2.0f + knob + static_cast<float>(place_) * (track.x - track.y), top + track.y * 0.5f), knob,
                  color("background", rgba8(0, 0, 0, 0), "knob"));
    text_beside(*this, p, text(), how, in, track.x);
}
void Toggle::describe(Fields &f) {
    std::string t = text();
    bool on = checked();
    f.text("text", t);
    f.flag("on", on);
    if (!f.reading()) return;
    set_text(t);
    set_checked(on);
    if (!f.single() || !painted_) place_ = on ? 1.0 : 0.0;    // (else it slides there)
}

void RadioGroup::set_value(std::string_view value) {
    value_ = value;
    for (RadioButton *b : buttons_) b->set_state("checked", b->value() == value_);
}
void RadioGroup::choose(std::string_view value) {
    if (value == value_) return;
    set_value(value);
    if (on_change) on_change(value_);
}

RadioButton::RadioButton(Ui &ui, std::string_view text, RadioGroupRef group, std::string_view value)
    : Is(ui, LayoutKind::place, "RadioButton"), text_(text), value_(value) {
    control().set_focusable(true);
    set_group(std::move(group));
}
void RadioButton::set_group(RadioGroupRef group) {
    if (group_) std::erase(group_->buttons_, this);
    group_ = group ? std::move(group) : std::make_shared<RadioGroup>();
    group_->buttons_.push_back(this);
    set_state("checked", checked());
}
void RadioButton::set_text(std::string_view text) {
    text_ = text;
    set_state("checked", checked());
    mark();
}
void RadioButton::gone() { std::erase(group_->buttons_, this); }
Vec2 RadioButton::measure(std::optional<float>) {
    const TextBox how = look();
    const float box = box_size(how.size);
    return beside(*this, text_, how, {box, box});
}
bool RadioButton::on_event(const ControlEvent &e) {
    if (!pressed(e)) return left_press(e);
    const RadioGroupRef group = group_;    // (kept while it calls the program)
    group->choose(std::string(value()));
    return true;
}
void RadioButton::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    const TextBox how = look();
    const float box = box_size(how.size), r = box * 0.5f, y = in.y + (in.h - box) * 0.5f;
    const Vec2 middle = vec2(in.x + r, y + r);
    p.fill_circle(middle, r, color("background", rgba8(0, 0, 0, 0), "ring"));
    draw_edge(*this, p, "ring", rect(in.x, y, box, box), r);
    if (checked()) p.fill_circle(middle, r * 0.42f, color("background", rgba8(255, 255, 255), "dot"));
    text_beside(*this, p, text_, how, in, box);
}
void RadioButton::describe(Fields &f) {
    RadioGroupRef group = group_;
    f.group("group", group);
    f.text("text", text_);
    if (f.reading() || !value_.empty()) f.text("value", value_);
    bool on = !value().empty() && group->value() == value();
    if (f.reading()) {
        set_group(group);
        on = false;
    }
    f.flag("checked", on);
    if (f.reading() && on) group->set_value(std::string(value()));
    mark();
}

// ---- numbers along a line ----

Slider::Slider(Ui &ui, double at, double from, double to, double by)
    : Is(ui, "Slider"), value(at), min(from), max(to), step(by) {}
double Slider::fraction() const {
    const double span = max - min;
    if (!(span > 0.0)) return 0.0;
    const double v = std::min(std::max(value, min), max);
    if (logarithmic && min > 0.0) return std::log(v / min) / std::log(max / min);
    return (v - min) / span;
}
double Slider::value_at(double fraction) const {
    const double f = std::min(std::max(fraction, 0.0), 1.0);
    if (logarithmic && min > 0.0) return min * std::pow(max / min, f);
    return min + (max - min) * f;
}
void Slider::choose(double to) {
    const double v = snapped(to, min, max, step);
    if (v == value) return;
    value = v;
    call(on_change, v);
}
Vec2 Slider::measure(std::optional<float>) {
    const float t = number("thickness", 20.0f);
    return vertical ? vec2(t, t * 4.0f) : vec2(t * 4.0f, t);
}
bool Slider::on_event(const ControlEvent &e) {
    switch (e.kind) {
    case ControlEventKind::down:
    case ControlEventKind::drag: {
        if (e.button != PointerButton::left) return false;
        const auto at = finlet::as<basic::Vec2>(e.pos);
        const float r = (vertical ? width() : height()) * 0.5f, length = std::max((vertical ? height() : width()) - 2.0f * r, 1.0f);
        const float along = ((vertical ? at.y : at.x) - r) / length;
        begin_edit();
        choose(value_at(vertical ? 1.0f - along : along));
        return true;
    }
    case ControlEventKind::up:
    case ControlEventKind::cancel: end_edit(); return true;
    case ControlEventKind::drag_start:
    case ControlEventKind::click: return true;
    case ControlEventKind::key: {
        if (e.mods & (mod_ctrl | mod_alt)) return false;
        double to = value;
        switch (e.key) {
        case Key::left: case Key::down: case Key::right: case Key::up: {
            const double way = e.key == Key::left || e.key == Key::down ? -1.0 : 1.0;
            to = step > 0.0 ? value + way * step : value_at(fraction() + way * 0.05);
            break;
        }
        case Key::home: to = min; break;
        case Key::end: to = max; break;
        default: return false;
        }
        begin_edit();
        choose(to);
        return true;
    }
    case ControlEventKind::key_up:
    case ControlEventKind::blur: end_edit(); return false;
    default: return false;
    }
}
void Slider::paint(Painter &p) {
    Widget::paint(p);
    const float w = width(), h = height(), t = number("track_height", 6.0f), f = static_cast<float>(fraction());
    const Color track = color("background", rgba8(0, 0, 0, 0), "track"), fill = color("background", rgba8(0, 0, 0, 0), "fill");
    if (vertical) {
        const float r = w * 0.5f, at = h - r - f * std::max(h - 2.0f * r, 0.0f), left = (w - t) * 0.5f;
        p.fill_rect(rect(left, 0.0f, t, h), track, t * 0.5f);
        draw_edge(*this, p, "track", rect(left, 0.0f, t, h), t * 0.5f);
        p.fill_rect(rect(left, at, t, h - at), fill, t * 0.5f);
        draw_knob(*this, p, vec2(r, at), r - 2.0f);
        return;
    }
    const float r = h * 0.5f, at = r + f * std::max(w - 2.0f * r, 0.0f), top = (h - t) * 0.5f;
    p.fill_rect(rect(0.0f, top, w, t), track, t * 0.5f);
    draw_edge(*this, p, "track", rect(0.0f, top, w, t), t * 0.5f);
    p.fill_rect(rect(0.0f, top, at, t), fill, t * 0.5f);
    draw_knob(*this, p, vec2(at, r), r - 2.0f);
}
void Slider::describe(Fields &f) {
    f.number("value", value);
    f.number("min", min);
    f.number("max", max);
    f.number("step", step);
    f.flag("vertical", vertical);
    f.flag("logarithmic", logarithmic);
    if (f.reading() && logarithmic && !(min > 0.0)) f.fail("min", "a logarithmic slider begins above 0");
    mark();
}

RangeSlider::RangeSlider(Ui &ui, double a, double b, double from, double to, double by)
    : Is(ui, "Slider"), low(a), high(b), min(from), max(to), step(by) {}
double RangeSlider::fraction(double v) const {
    const double span = max - min;
    return span > 0.0 ? std::min(std::max((v - min) / span, 0.0), 1.0) : 0.0;
}
void RangeSlider::choose(double to) {
    const double v = snapped(to, min, max, step);
    const double a = upper_ ? low : std::min(v, high), b = upper_ ? std::max(v, low) : high;
    if (a == low && b == high) return;
    low = a;
    high = b;
    call(on_change, a, b);
}
Vec2 RangeSlider::measure(std::optional<float>) {
    const float t = number("thickness", 20.0f);
    return vec2(t * 5.0f, t);
}
bool RangeSlider::on_event(const ControlEvent &e) {
    switch (e.kind) {
    case ControlEventKind::down:
    case ControlEventKind::drag: {
        if (e.button != PointerButton::left) return false;
        const float r = height() * 0.5f;
        const double f = (static_cast<float>(e.pos.x) - r) / std::max(width() - 2.0f * r, 1.0f);
        const double v = min + (max - min) * std::min(std::max(f, 0.0), 1.0);
        if (e.kind == ControlEventKind::down) {
            begin_edit();
            upper_ = low == high ? v >= high : v > high || std::fabs(v - high) < std::fabs(v - low);
        }
        choose(v);
        return true;
    }
    case ControlEventKind::up:
    case ControlEventKind::cancel: end_edit(); return true;
    case ControlEventKind::drag_start:
    case ControlEventKind::click: return true;
    case ControlEventKind::key: {
        const bool more = e.key == Key::right || e.key == Key::up;
        if ((!more && e.key != Key::left && e.key != Key::down) || e.mods & mod_ctrl) return false;
        const double by = step > 0.0 ? step : (max - min) * 0.05;
        begin_edit();
        choose((upper_ ? high : low) + (more ? by : -by));
        return true;
    }
    case ControlEventKind::key_up:
    case ControlEventKind::blur: end_edit(); return false;
    default: return false;
    }
}
void RangeSlider::paint(Painter &p) {
    Widget::paint(p);
    const float w = width(), h = height(), t = number("track_height", 6.0f), r = h * 0.5f, room = std::max(w - 2.0f * r, 0.0f);
    const float a = r + static_cast<float>(fraction(low)) * room, b = r + static_cast<float>(fraction(high)) * room;
    const Rect track = rect(0.0f, (h - t) * 0.5f, w, t);
    p.fill_rect(track, color("background", rgba8(0, 0, 0, 0), "track"), t * 0.5f);
    draw_edge(*this, p, "track", track, t * 0.5f);
    p.fill_rect(rect(a, (h - t) * 0.5f, b - a, t), color("background", rgba8(0, 0, 0, 0), "fill"));
    draw_knob(*this, p, vec2(a, r), r - 2.0f);
    draw_knob(*this, p, vec2(b, r), r - 2.0f);
}
void RangeSlider::describe(Fields &f) {
    f.number("low", low);
    f.number("high", high);
    f.number("min", min);
    f.number("max", max);
    f.number("step", step);
}

// ---- to look at ----

ProgressBar::ProgressBar(Ui &ui, double at, std::string_view text)
    : Is(ui, LayoutKind::place, "ProgressBar"), value(at), text_(text) {}
void ProgressBar::set_text(std::string_view text) {
    if (text_ == text) return;
    text_ = text;
    mark();
}
Vec2 ProgressBar::measure(std::optional<float>) {
    const float t = number("thickness", 12.0f);
    if (text_.empty()) return vec2(t * 4.0f, t);
    const auto s = finlet::as<basic::Vec2>(size_of(*this, text_, look()));
    return vec2(s.x + 8.0f, std::max(t, s.y + 4.0f));
}
void ProgressBar::paint(Painter &p) {
    Widget::paint(p);
    const float w = width(), h = height(), radius = number("radius");
    const Color fill = color("background", rgba8(0, 0, 0, 0), "fill");
    float full = 0.0f;
    if (busy) {
        const double at = std::fmod(ui().now() * 0.7, 1.3) - 0.3;
        const float a = static_cast<float>(std::max(at, 0.0)) * w, b = static_cast<float>(std::min(at + 0.3, 1.0)) * w;
        if (b > a) p.fill_rect(rect(a, 0.0f, b - a, h), fill, radius);
        ui().animate();
    } else {
        full = w * static_cast<float>(std::min(std::max(value, 0.0), 1.0));
        if (full > 0.0f) p.fill_rect(rect(0.0f, 0.0f, full, h), fill, radius);
    }
    if (text_.empty()) return;
    // In the colour of what it is on.
    const Rect room = rect(4.0f, 0.0f, std::max(w - 8.0f, 0.0f), h);
    for (bool on_fill : {false, true}) {
        TextBox how = look(on_fill ? "fill" : "");
        how.x = TextAlign::center;
        p.push_clip(on_fill ? rect(0.0f, 0.0f, full, h) : rect(full, 0.0f, w - full, h));
        p.text(text_, room, how);
        p.pop_clip();
    }
}
void ProgressBar::describe(Fields &f) {
    f.number("value", value);
    f.text("text", text_);
    f.flag("busy", busy);
    mark();
}

Spinner::Spinner(Ui &ui) : Is(ui, LayoutKind::place, "Spinner") { control().set_takes_pointer(false); }
Vec2 Spinner::measure(std::optional<float>) {
    const float t = number("thickness", 20.0f);
    return vec2(t, t);
}
void Spinner::paint(Painter &p) {
    Widget::paint(p);
    const float w = width(), h = height(), r = std::min(w, h) * 0.5f - 2.0f;
    const double turn = std::fmod(ui().now() * 5.0, 2.0 * std::numbers::pi);
    Vec2 points[25];
    for (int i = 0; i < 25; ++i) {
        const double a = turn + 1.5 * std::numbers::pi * i / 24.0;
        points[i] = vec2(w * 0.5f + r * static_cast<float>(std::cos(a)), h * 0.5f + r * static_cast<float>(std::sin(a)));
    }
    p.polyline(points, 2.0f, look().color);
    ui().animate();
}

Separator::Separator(Ui &ui, std::string_view heading, bool up)
    : Is(ui, LayoutKind::place, "MenuSeparator"), text(heading), vertical(up) {
    control().set_takes_pointer(false);
}
Vec2 Separator::measure(std::optional<float>) {
    const float t = number("thickness", 9.0f);
    if (text.empty()) return vec2(t, t);
    const auto s = finlet::as<basic::Vec2>(size_of(*this, text, look()));
    return vec2(s.x + 40.0f, std::max(t, s.y + 4.0f));
}
void Separator::paint(Painter &p) {
    const Color c = color("background");
    const float w = width(), h = height();
    if (!text.empty()) {
        const TextBox how = shortened(look());
        const float y = std::nearbyint(h * 0.5f), end = 16.0f + ui().fonts().width(how.font, how.size, text);
        p.fill_rect(rect(2.0f, y, 8.0f, line_width), c);
        p.text(text, rect(16.0f, 0.0f, std::max(w - 16.0f, 0.0f), h), how);
        p.fill_rect(rect(end + 6.0f, y, std::max(w - end - 8.0f, 0.0f), line_width), c);
    } else if (vertical) {
        p.fill_rect(rect(std::nearbyint(w * 0.5f), 2.0f, line_width, std::max(h - 4.0f, 0.0f)), c);
    } else {
        p.fill_rect(rect(2.0f, std::nearbyint(h * 0.5f), std::max(w - 4.0f, 0.0f), line_width), c);
    }
}
void Separator::describe(Fields &f) {
    f.flag("vertical", vertical);
    f.text("text", text);
    mark();
}

Drawing::Drawing(Ui &ui, Vec2 size, std::function<void(Painter &, Rect)> draw)
    : Is(ui, LayoutKind::place), on_draw(std::move(draw)) {
    control().set_size(size);
    control().set_takes_pointer(false);
}
void Drawing::paint(Painter &p) {
    if (on_draw) on_draw(p, bounds());
}

// ---- pictures ----

Image::Image(Ui &ui, std::shared_ptr<Bitmap> bitmap, bool smooth) : textures_(ui.textures_ref()), bitmap_(std::move(bitmap)), smooth_(smooth) {
    if (bitmap_) texture_ = ui.textures().add(bitmap_, smooth ? TextureFilter::linear : TextureFilter::nearest);
}
Image::Image(TextureId texture, Vec2 size) : texture_(texture), size_(as<basic::Vec2>(size)) {}
Image::~Image() {
    if (!bitmap_) return;
    if (const std::shared_ptr<Textures> all = textures_.lock()) all->remove(texture_);
}
Vec2 Image::size() const noexcept {
    return bitmap_ ? vec2(static_cast<float>(bitmap_->width()), static_cast<float>(bitmap_->height())) : as<Vec2>(size_);
}
ImageRef decode_image(Ui &ui, std::span<const std::uint8_t> file, bool smooth) {
    Bitmap b = Bitmap::decode(file);
    if (b.bounds().empty()) return nullptr;
    return std::make_shared<Image>(ui, std::make_shared<Bitmap>(std::move(b)), smooth);
}

Picture::Picture(Ui &ui, ImageRef image, Fit how) : Is(ui, LayoutKind::place, "Picture"), fit(how), image_(std::move(image)) {}
void Picture::set_image(ImageRef image) {
    image_ = std::move(image);
    mark();
}
Vec2 Picture::measure(std::optional<float>) { return image_ ? image_->size() : vec2(0.0f, 0.0f); }
void Picture::paint(Painter &p) {
    Widget::paint(p);
    if (!image_ || image_->texture().none()) return;
    auto size = finlet::as<basic::Vec2>(image_->size());
    if (!(size.x > 0.0f) || !(size.y > 0.0f)) return;
    const basic::Rect in = inner();
    if (fit == Fit::stretch) {
        size = {in.w, in.h};
    } else if (fit != Fit::none) {
        const float x = in.w / size.x, y = in.h / size.y;
        size = mul(size, fit == Fit::cover ? std::max(x, y) : std::min(x, y));
    }
    p.push_clip(control().content_rect());
    p.image(rect(in.x + (in.w - size.x) * 0.5f, in.y + (in.h - size.y) * 0.5f, size.x, size.y), image_->texture(),
            vec2(0.0f, 0.0f), vec2(1.0f, 1.0f), tint);
    p.pop_clip();
}
void Picture::describe(Fields &f) {
    f.image("image", image_);
    f.choice("fit", fit, fit_names);
    f.color("tint", tint);
    mark();
}

PictureButton::PictureButton(Ui &ui, ImageRef image, std::string_view text, float size)
    : Is(ui, text), image_(std::move(image)), size_(size) {
    control().set_classes("picture");
}
void PictureButton::set_image(ImageRef image) {
    image_ = std::move(image);
    mark();
}
void PictureButton::set_size(float v) {
    size_ = v;
    mark();
}
basic::Vec2 PictureButton::picture() const {
    const auto s = image_ ? finlet::as<basic::Vec2>(image_->size()) : basic::Vec2{};
    return size_ > 0.0f && s.y > 0.0f ? basic::Vec2{s.x * size_ / s.y, size_} : s;
}
Vec2 PictureButton::measure(std::optional<float>) {
    const basic::Vec2 s = picture();
    if (text().empty()) return vec2(s.x, s.y);
    const auto t = finlet::as<basic::Vec2>(size_of(*this, text(), look()));
    return vec2(s.x + 6.0f + t.x, std::max(s.y, t.y));
}
void PictureButton::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    const basic::Vec2 s = picture();
    const TextBox how = look();
    const float room = s.x + (text().empty() ? 0.0f : 6.0f + ui().fonts().width(how.font, how.size, text()));
    const float x = in.x + std::max((in.w - room) * 0.5f, 0.0f);
    if (image_ && !image_->texture().none())
        p.image(rect(x, in.y + (in.h - s.y) * 0.5f, s.x, s.y), image_->texture(), vec2(0.0f, 0.0f), vec2(1.0f, 1.0f),
                rgba8(255, 255, 255, finlet::as<basic::Color>(how.color).a));
    if (!text().empty()) p.text(text(), rect(x + s.x + 6.0f, in.y, std::max(in.w - s.x - 6.0f, 0.0f), in.h), how);
}
void PictureButton::describe(Fields &f) {
    Button::describe(f);
    f.image("image", image_);
    f.number("size", size_);
    mark();
}

}  // namespace finlet
