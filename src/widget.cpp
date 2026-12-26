#include "finlet/widget.hpp"

#include <algorithm>
#include <cmath>

#include "finlet/form.hpp"

namespace finlet {

Widget::Widget(Ui &ui, LayoutKind layout, std::string_view style_type)
    : ui_(ui), control_(&ui.tree().create(layout, this)), id_(control_->id()) {
    if (!style_type.empty()) set_type(style_type);
    detail::use_popups(ui);
}

void Widget::set_type(std::string_view style_type) {
    Styles &names = ui_.styles();
    StyleName t = names.find(style_type);
    if (!names.is_type(t)) t = names.declare_type(style_type);
    if (control_) control_->set_type(t);
}

Vector<Widget *> Widget::children() const {
    Vector<Widget *> out;
    if (control_)
        for (Control *c : control_->children())
            if (Widget *w = of(c)) out.push_back(w);
    return out;
}

bool Widget::add_child(Widget &child, std::size_t index) {
    return control_ && child.control_ && ui_.tree().add_child(*control_, *child.control_, index);
}
bool Widget::show(WindowId window) { return control_ && ui_.router().add_root(*control_, window); }
bool Widget::destroy() { return control_ && ui_.tree().destroy(*control_); }
void Widget::clear() {
    while (control_ && !control_->children().empty())
        if (!ui_.tree().destroy(*control_->children().back())) return;
}

float Widget::number(std::string_view value, float fallback, std::string_view part) const {
    return control_ ? control_->style(style_name(value), style_name(part)).value_or(fallback) : fallback;
}
Color Widget::color(std::string_view value, Color fallback, std::string_view part) const {
    return control_ ? control_->color_now(style_name(value), style_name(part)).value_or(fallback) : fallback;
}
TextBox Widget::look(std::string_view part) const {
    if (!control_) return {};
    DrawList none;
    TextBox t = Painter(none, ui_.fonts()).text_style(*control_, style_name(part));
    t.y = TextAlign::center;
    return t;
}
float Widget::line_height(const TextBox &look) noexcept { return std::ceil(look.size * 1.25f); }
void Widget::set_state(std::string_view state, bool on) {
    if (!control_) return;
    if (StateMask mask = ui_.styles().declare_state(state)) control_->set_state(mask, on);
}

Vec2 Widget::measure(std::optional<float>) { return vec2(0.0f, 0.0f); }
void Widget::place(Rect) {}
bool Widget::hit(Vec2 point) { return contains(bounds(), point); }
void Widget::paint(Painter &p) {
    p.box(*control_, bounds());
    p.focus_ring(*control_, bounds());
}
void Widget::describe(Fields &f) { f.children(*this); }

bool Widget::event(Control &c, const ControlEvent &e) {
    if (e.phase == Phase::capture) {
        if (on_capture(e)) return true;
        if (!control_) return true;    // it was destroyed
        // A scroll takes a finger's drag on the way down.
        return c.kind() == LayoutKind::scroll && ScrollDelegate::event(c, e);
    }
    if (on_event(e)) return true;
    if (!control_) return true;    // it was destroyed
    if (on_files && (e.kind == ControlEventKind::files_over || e.kind == ControlEventKind::files_leave ||
                     e.kind == ControlEventKind::files_drop)) {
        set_state("files", e.kind == ControlEventKind::files_over);
        if (e.kind == ControlEventKind::files_drop) {
            Vector<std::string> paths;
            for (std::string_view rest = e.text; !rest.empty();) {
                const std::size_t end = std::min(rest.find('\n'), rest.size());
                if (end > 0) paths.emplace_back(rest.substr(0, end));
                rest.remove_prefix(std::min(end + 1, rest.size()));
            }
            on_files(paths);
        }
        return true;
    }
    return c.kind() == LayoutKind::scroll && ScrollDelegate::event(c, e);
}
void Widget::draw_over(Control &c, Painter &p) {
    if (c.kind() == LayoutKind::scroll) ScrollDelegate::draw_over(c, p);
    paint_over(p);
}
void Widget::destroyed(Control &c) {
    ScrollDelegate::destroyed(c);
    control_ = nullptr;
    gone();
    ui_.retire(std::unique_ptr<ControlDelegate>(this));
}

// ---- boxes ----

Root::Root(Ui &ui) : Is(ui, LayoutKind::panel) {
    control().set_takes_pointer(false);
    control().set_anchor(Anchor::full());
}

Flex::Flex(Ui &ui, Direction direction, const FlexOptions &o) : Is(ui, LayoutKind::flex, "Flex") {
    Control &c = control();
    c.set_takes_pointer(false);
    c.set_direction(direction);
    c.set_align(o.align);
    c.set_justify(o.justify);
    c.set_wrap(o.wrap);
    if (o.gap) c.set_gap(*o.gap);
}

Grid::Grid(Ui &ui, std::uint32_t columns, std::optional<float> gap) : Is(ui, LayoutKind::grid, "Grid") {
    control().set_takes_pointer(false);
    control().set_columns(std::max(columns, 1u));
    if (gap) control().set_gap(*gap);
}

Center::Center(Ui &ui) : Is(ui, LayoutKind::center) { control().set_takes_pointer(false); }

Spacer::Spacer(Ui &ui, float grow) : Is(ui, LayoutKind::place) {
    control().set_takes_pointer(false);
    control().set_grow(grow);
}

Scroll::Scroll(Ui &ui, bool horizontal, bool vertical) : Is(ui, LayoutKind::scroll, "Scroll") {
    control().set_scroll_axes(horizontal, vertical);
}

}  // namespace finlet
