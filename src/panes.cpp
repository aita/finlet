#include "finlet/panes.hpp"

#include <algorithm>
#include <cmath>

#include "finlet/form.hpp"

namespace finlet {

namespace {

constexpr float edge_width = 5.0f;    // how wide the sides are that resize an InnerWindow
constexpr const char *direction_names[] = {"row", "column"};

bool left(const ControlEvent &e) noexcept { return e.button == PointerButton::left; }
/* A widget that another made inside itself, or null when the program destroyed it. */
template <class W>
W *part(Ui &ui, ControlId id) noexcept {
    return static_cast<W *>(Widget::of(ui.tree().get(id)));
}

/* A style value of a part, in states of the program's choice. */
float number_of(const Control &c, std::string_view value, float fallback, std::string_view part, StateMask states) {
    Styles &names = *c.tree().styles();
    return c.style(names.find(value), names.find(part), states).value_or(fallback);
}
Color color_of(const Control &c, std::string_view value, Color fallback, std::string_view part, StateMask states) {
    Styles &names = *c.tree().styles();
    return c.color_now(names.find(value), names.find(part), states).value_or(fallback);
}
bool nothing(Color c) noexcept {
    const auto b = as<basic::Color>(c);
    return (b.r | b.g | b.b | b.a) == 0;
}
TextBox text_look(Painter &p, const Control &c, std::string_view part, StateMask states) {
    TextBox t = p.text_style(c, c.tree().styles()->find(part), states);
    t.y = TextAlign::center;
    return t;
}
TextBox shortened(TextBox t) noexcept {
    t.overflow = TextOverflow::ellipsis;
    return t;
}

}  // namespace

// ---- side by side ----

Divider::Divider(Ui &ui, Direction direction, std::size_t index)
    : Is(ui, LayoutKind::place, "Split"), index_(index) {
    control().set_cursor(direction == Direction::row ? Cursor::resize_ew : Cursor::resize_ns);
}
bool Divider::on_event(const ControlEvent &e) {
    Widget *up = parent();
    Split *split = up ? up->as<Split>() : nullptr;
    if (!split) return false;
    const auto pos = finlet::as<basic::Vec2>(e.pos);
    const float at = split->direction() == Direction::row ? pos.x : pos.y;
    if (e.kind == ControlEventKind::down && left(e)) {
        grab_ = at;
        return true;
    }
    if (e.kind == ControlEventKind::drag && left(e)) {
        split->drag(index_, at - grab_);
        return true;
    }
    return e.kind == ControlEventKind::drag_start || e.kind == ControlEventKind::up || e.kind == ControlEventKind::click;
}
void Divider::paint(Painter &p) {
    Widget *up = parent();
    Split *split = up ? up->as<Split>() : nullptr;
    draw_divider(p, control(), !split || split->direction() == Direction::row);
}

void draw_divider(Painter &p, const Control &of, bool upright) {
    const auto r = finlet::as<basic::Rect>(of.rect());
    p.box(of, rect(0.0f, 0.0f, r.w, r.h), of.tree().styles()->find("divider"));
    const float line = of.states() & (state::hover | state::held) ? 3.0f : 1.0f;
    const Color c = color_of(of, "border_color", rgba8(0, 0, 0, 0), "divider", of.states());
    if (upright) p.fill_rect(rect((r.w - line) * 0.5f, 0.0f, line, r.h), c);
    else p.fill_rect(rect(0.0f, (r.h - line) * 0.5f, r.w, line), c);
}

Split::Split(Ui &ui, Direction direction) : Is(ui, LayoutKind::custom, "Split"), direction_(direction) {
    control().set_takes_pointer(false);
}
Control *Split::inside(ControlId id) const noexcept {
    Control *c = ui().tree().get(id);
    return c && alive() && c->parent() == &control() ? c : nullptr;
}
bool Split::add_pane(Control &pane, double weight, double size) {
    if (!alive()) return false;
    if (!panes_.empty()) {
        Divider &d = make<Divider>(ui(), direction_, dividers_.size());
        dividers_.push_back(d.id());
        add_child(d);
    }
    if (!ui().tree().add_child(control(), pane)) {
        if (!panes_.empty()) {
            if (Control *d = inside(dividers_.back())) ui().tree().destroy(*d);
            dividers_.pop_back();
        }
        return false;
    }
    panes_.push_back({pane.id(), weight, size});
    return true;
}
Vector<Widget *> Split::panes() const {
    Vector<Widget *> out;
    for (const Pane &p : panes_)
        if (Widget *w = Widget::of(inside(p.id))) out.push_back(w);
    return out;
}
Vector<double> Split::weights() const {
    Vector<double> out;
    for (const Pane &p : panes_)
        if (inside(p.id)) out.push_back(p.weight);
    return out;
}
Vector<double> Split::sizes() const {
    Vector<double> out;
    for (const Pane &p : panes_)
        if (inside(p.id)) out.push_back(p.size);
    return out;
}
bool Split::set_pane(std::size_t i, double weight, double size) {
    prune();
    if (i >= panes_.size()) return false;
    panes_[i].weight = weight;
    panes_[i].size = size;
    mark();
    return true;
}
void Split::prune() {
    std::erase_if(panes_, [&](const Pane &p) { return !inside(p.id); });
    while (!dividers_.empty() && dividers_.size() >= panes_.size()) {
        if (Control *d = inside(dividers_.back())) ui().tree().destroy(*d);
        dividers_.pop_back();
    }
}
Vec2 Split::measure(std::optional<float>) {
    const float line = number("thickness", 5.0f);
    float w = 0.0f, h = 0.0f;
    std::size_t n = 0;
    for (const Pane &pane : panes_) {
        Control *c = inside(pane.id);
        if (!c) continue;
        const auto size = finlet::as<basic::Vec2>(c->min_size());
        const float between = n++ ? line : 0.0f;
        if (direction_ == Direction::row) {
            w += size.x + between;
            h = std::max(h, size.y);
        } else {
            w = std::max(w, size.x);
            h += size.y + between;
        }
    }
    return vec2(w, h);
}
void Split::place(Rect content) {
    prune();
    const std::size_t n = panes_.size();
    shown_.assign(n, 0.0f);
    if (n == 0) return;
    const auto in = finlet::as<basic::Rect>(content);
    const bool row = direction_ == Direction::row;
    const float line = number("thickness", 5.0f);
    const float room = std::max((row ? in.w : in.h) - line * static_cast<float>(n - 1), 0.0f);
    float fixed = 0.0f;
    double weight = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const Pane &pane = panes_[i];
        if (pane.weight > 0.0) {
            weight += pane.weight;
            continue;
        }
        const auto needs = finlet::as<basic::Vec2>(inside(pane.id)->min_size());
        const float size = pane.size >= 0.0 ? static_cast<float>(pane.size) : (row ? needs.x : needs.y);
        shown_[i] = std::min(size, std::max(room - fixed, 0.0f));
        fixed += shown_[i];
    }
    for (std::size_t i = 0; i < n; ++i)
        if (panes_[i].weight > 0.0)
            shown_[i] = static_cast<float>(std::max(room - fixed, 0.0f) * panes_[i].weight / weight);
    Tree &tree = ui().tree();
    float at = row ? in.x : in.y;
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0) {
            if (Control *d = inside(dividers_[i - 1]))
                tree.place_rounded(*d, row ? rect(at, in.y, line, in.h) : rect(in.x, at, in.w, line));
            at += line;
        }
        tree.place_rounded(*inside(panes_[i].id),
                           row ? rect(at, in.y, shown_[i], in.h) : rect(in.x, at, in.w, shown_[i]));
        at += shown_[i];
    }
}
void Split::drag(std::size_t i, float by) {
    constexpr float least = 24.0f;
    if (i + 1 >= shown_.size() || shown_.size() != panes_.size()) return;
    if (shown_[i] + shown_[i + 1] < 2.0f * least) return;    // there is no room to share
    by = std::max(std::min(by, shown_[i + 1] - least), least - shown_[i]);
    shown_[i] += by;
    shown_[i + 1] -= by;
    for (std::size_t k = 0; k < shown_.size(); ++k) {
        if (panes_[k].weight > 0.0) panes_[k].weight = std::max(static_cast<double>(shown_[k]), 0.001);
        else panes_[k].size = shown_[k];
    }
    mark();
    call(on_change);
}
void Split::describe(Fields &f) {
    f.choice("direction", direction_, direction_names);
    if (f.single()) return mark();
    Vector<double> weights, sizes;
    Vector<Widget *> list;
    bool weighted = false, sized = false;
    if (!f.reading()) {
        prune();
        for (const Pane &p : panes_) {
            weights.push_back(p.weight);
            sizes.push_back(p.size);
            weighted = weighted || p.weight != 1.0;
            sized = sized || p.size >= 0.0;
        }
        list = panes();
    }
    if (f.reading() || weighted) f.numbers("weights", weights);
    if (f.reading() || sized) f.numbers("sizes", sizes);
    f.widgets("children", list);
    if (!f.reading()) return;
    for (std::size_t i = 0; i < list.size(); ++i)
        add_pane(*list[i], i < weights.size() ? weights[i] : 1.0, i < sizes.size() ? sizes[i] : -1.0);
}

// ---- tabs ----

TabPage::TabPage(Ui &ui, std::string_view heading, Widget *content, std::function<void()> close)
    : Is(ui, LayoutKind::panel, "TabPage"), title(heading), on_close(std::move(close)) {
    if (content) {
        content->control().set_anchor(Anchor::full());
        add_child(*content);
    }
}
void TabPage::describe(Fields &f) {
    f.leave_out("visible");    // the Tabs decide it
    f.text("title", title);
    if (f.single()) {
        if (Widget *up = parent()) up->control().mark_layout();
        return;
    }
    f.children(*this);
}

Vector<TabSpot> tab_spots(const Fonts &fonts, const TextBox &look, const Vector<TabPage *> &pages, float room) {
    Vector<TabSpot> out;
    float x = 0.0f;
    for (const TabPage *page : pages) {
        const float w = fonts.width(look.font, look.size, page->title) + 28.0f + (page->on_close ? 14.0f : 0.0f);
        out.push_back({x, w});
        x += w;
    }
    if (x > room && x > 0.0f) {    // they share what there is
        const float by = room / x;
        for (TabSpot &s : out) s = {s.x * by, s.width * by};
    }
    return out;
}
int tab_at(const Vector<TabSpot> &spots, float x) noexcept {
    for (std::size_t i = 0; i < spots.size(); ++i)
        if (x >= spots[i].x && x < spots[i].x + spots[i].width) return static_cast<int>(i);
    return -1;
}
void draw_tabs(Painter &p, const Control &of, const Vector<TabPage *> &pages, const Vector<TabSpot> &spots, int selected,
               float top) {
    Styles &names = *of.tree().styles();
    const StateMask now = of.states();
    const float w = static_cast<float>(of.rect().w);
    p.box(of, rect(0.0f, 0.0f, w, top), names.find("strip"));
    const Color line = color_of(of, "border_color", rgba8(0, 0, 0, 0), "strip", now);
    p.fill_rect(rect(0.0f, top - 1.0f, w, 1.0f), line);
    const float mark = number_of(of, "tab_line", 2.0f, {}, now);    // of the chosen one, above or below
    const bool low = number_of(of, "tab_line_low", 0.0f, {}, now) > 0.0f;
    const float gap = number_of(of, "tab_gap", 1.0f, {}, now);      // a line between them
    const StateMask chosen = names.declare_state("selected");
    for (std::size_t i = 0; i < spots.size() && i < pages.size(); ++i) {
        const float x = spots[i].x, tw = spots[i].width;
        const bool is_chosen = static_cast<int>(i) == selected;
        const StateMask states = is_chosen ? chosen : state::none;
        // (Their borders lie on each other, not side by side.)
        p.box(of, rect(x, 0.0f, gap > 0.0f ? tw : tw + 1.0f, top), names.find("tab"), states);
        TextBox look = shortened(text_look(p, of, "tab", states));
        look.x = TextAlign::center;
        const float cross = pages[i]->on_close ? 14.0f : 0.0f;
        if (is_chosen) {
            if (number_of(of, "border_width", 0.0f, "tab", states) > 0.0f)    // open to its page
                p.fill_rect(rect(x + 1.0f, top - 1.0f, tw - 2.0f, 1.0f),
                            color_of(of, "background", rgba8(0, 0, 0, 0), "tab", states));
            if (mark > 0.0f)
                p.fill_rect(rect(x, low ? top - mark : 0.0f, tw, mark), color_of(of, "border_color", look.color, "tab", states));
        }
        p.text(pages[i]->title, rect(x + 14.0f, 0.0f, std::max(tw - 28.0f - cross, 0.0f), top), look);
        if (cross > 0.0f) draw_cross(p, vec2(x + tw - 13.0f, top * 0.5f), 3.5f, look.color);
    }
    if (gap > 0.0f)    // (after all, whose sides would cover them)
        for (const TabSpot &s : spots) p.fill_rect(rect(s.x + s.width - gap, 0.0f, gap, top), line);
}

Tabs::Tabs(Ui &ui, std::function<void(int)> change) : Is(ui, LayoutKind::custom, "Tabs"), on_change(std::move(change)) {
    control().set_focusable(true);
}
Vector<TabPage *> Tabs::pages() const {
    Vector<TabPage *> out;
    for (Widget *w : children())
        if (TabPage *page = w->as<TabPage>()) out.push_back(page);
    return out;
}
bool Tabs::add_page(TabPage &page, int index) {
    const int count = static_cast<int>(pages().size());
    if (index < 0 || index > count) index = count;
    if (!add_child(page, static_cast<std::size_t>(index))) return false;
    if (index <= selected_ && count > 0) ++selected_;
    show_selected();
    return true;
}
void Tabs::remove_page(TabPage &page) {
    const Vector<TabPage *> all = pages();
    const auto found = std::find(all.begin(), all.end(), &page);
    if (found == all.end()) return;
    const int i = static_cast<int>(found - all.begin());
    if (!page.destroy()) return;
    if (selected_ > i || selected_ >= static_cast<int>(all.size()) - 1) selected_ = std::max(selected_ - 1, 0);
    show_selected();
}
void Tabs::set_selected(int i) {
    selected_ = i;
    show_selected();
}
TabPage *Tabs::page() const {
    const Vector<TabPage *> all = pages();
    return selected_ >= 0 && selected_ < static_cast<int>(all.size()) ? all[static_cast<std::size_t>(selected_)] : nullptr;
}
void Tabs::show_selected() {
    const Vector<TabPage *> all = pages();
    for (std::size_t i = 0; i < all.size(); ++i) all[i]->control().set_visible(static_cast<int>(i) == selected_);
}
void Tabs::choose(int i) {
    if (i < 0 || i >= static_cast<int>(pages().size()) || i == selected_) return;
    set_selected(i);
    call(on_change, i);
}
Vector<TabSpot> Tabs::tab_places() const { return tab_spots(ui().fonts(), look("tab"), pages(), width()); }
Vec2 Tabs::measure(std::optional<float>) {
    float w = 0.0f, h = 0.0f;
    for (TabPage *page : pages()) {
        const auto size = finlet::as<basic::Vec2>(page->control().min_size());
        w = std::max(w, size.x);
        h = std::max(h, size.y);
    }
    return vec2(w, h + number("tab_height", 28.0f));
}
void Tabs::place(Rect content) {
    const Vector<TabPage *> all = pages();
    // The program may have destroyed the page that was shown.
    if (!all.empty() && selected_ >= static_cast<int>(all.size())) selected_ = static_cast<int>(all.size()) - 1;
    show_selected();
    const auto in = finlet::as<basic::Rect>(content);
    const float top = number("tab_height", 28.0f);
    for (TabPage *page : all)
        ui().tree().place_rounded(page->control(), rect(in.x, in.y + top, in.w, std::max(in.h - top, 0.0f)));
}
bool Tabs::on_event(const ControlEvent &e) {
    const auto pos = finlet::as<basic::Vec2>(e.pos);
    const bool own = e.target == id();
    if ((e.kind == ControlEventKind::down || e.kind == ControlEventKind::click) && own) {
        const Vector<TabSpot> spots = tab_places();
        const int i = pos.y >= number("tab_height", 28.0f) ? -1 : tab_at(spots, pos.x);
        if (e.kind == ControlEventKind::down) {
            if (left(e)) choose(i);
            return i >= 0;
        }
        if (i < 0) return false;
        TabPage *page = pages()[static_cast<std::size_t>(i)];
        const TabSpot s = spots[static_cast<std::size_t>(i)];
        if (e.button == PointerButton::middle || (left(e) && pos.x >= s.x + s.width - 22.0f)) call(page->on_close);
        return true;
    }
    if (e.kind != ControlEventKind::key) return false;
    if (control().states() & state::focus && (e.key == Key::left || e.key == Key::right)) {
        choose(selected_ + (e.key == Key::right ? 1 : -1));
        return true;
    }
    const int n = static_cast<int>(pages().size());
    if (e.key == Key::tab && e.mods & mod_ctrl && n > 0) {
        choose(((selected_ + (e.mods & mod_shift ? -1 : 1)) % n + n) % n);
        return true;
    }
    return false;
}
void Tabs::paint(Painter &p) {
    const float w = width();
    p.box(control(), bounds());
    const float top = number("tab_height", 28.0f);
    draw_tabs(p, control(), pages(), tab_places(), selected_, top);
    p.focus_ring(control(), rect(0.0f, 0.0f, w, top));
}
void Tabs::describe(Fields &f) {
    int selected = selected_;
    f.whole("selected", selected);
    if (f.single()) {
        if (selected != selected_) set_selected(selected);
        return;
    }
    Vector<Widget *> list;
    if (!f.reading()) list = children();
    f.widgets("children", list);
    if (!f.reading() || f.failed()) return;
    for (Widget *w : list) {
        TabPage *page = w->as<TabPage>();
        if (!page) return f.fail("children", "TabPages are wanted");
        add_page(*page);
    }
    if (!list.empty()) {
        if (selected < 0 || selected >= static_cast<int>(list.size())) return f.fail("selected", "there is no such page");
        set_selected(selected);
    }
}

// ---- what opens and closes ----

CollapsingHeader::CollapsingHeader(Ui &ui, std::string_view heading)
    : Is(ui, LayoutKind::place, "Collapsing"), text(heading) {
    control().set_focusable(true);
}
Vec2 CollapsingHeader::measure(std::optional<float>) {
    const TextBox how = look();
    const auto s = finlet::as<basic::Vec2>(text_size(ui().fonts(), text, how));
    return vec2(s.x + how.size * 1.2f, s.y);
}
bool CollapsingHeader::on_event(const ControlEvent &e) {
    Widget *up = parent();
    Collapsing *fold = up ? up->as<Collapsing>() : nullptr;
    if (e.kind == ControlEventKind::down || e.kind == ControlEventKind::up) return left(e);
    if ((e.kind == ControlEventKind::click && left(e)) || e.kind == ControlEventKind::confirm) {
        if (fold) fold->toggle();
        return true;
    }
    if (e.kind == ControlEventKind::key && (e.key == Key::left || e.key == Key::right)) {
        if (fold && fold->is_open() != (e.key == Key::right)) fold->toggle();
        return true;
    }
    return false;
}
void CollapsingHeader::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    const TextBox how = look();
    const float s = how.size;
    Widget *up = parent();
    Collapsing *fold = up ? up->as<Collapsing>() : nullptr;
    draw_arrow(p, fold && fold->is_open() ? Side::down : Side::right, vec2(in.x + s * 0.4f, in.y + in.h * 0.5f), s * 0.3f,
               how.color);
    p.text(text, rect(in.x + s * 1.2f, in.y, std::max(in.w - s * 1.2f, 0.0f), in.h), shortened(how));
}

Collapsing::Collapsing(Ui &ui, std::string_view text, bool open, std::function<void(bool)> change)
    : Is(ui), on_change(std::move(change)), text_(text), open_(open) {
    header_ = add<CollapsingHeader>(text).id();
    VBox &inside = add<VBox>();
    body_ = inside.id();
    inside->set_padding(edges(18.0f, 2.0f, 0.0f, 4.0f));
    inside->set_visible(open);
}
CollapsingHeader &Collapsing::header() const noexcept { return *part<CollapsingHeader>(ui(), header_); }
VBox &Collapsing::body() const noexcept { return *part<VBox>(ui(), body_); }
void Collapsing::set_text(std::string_view text) {
    text_ = text;
    CollapsingHeader *line = part<CollapsingHeader>(ui(), header_);
    if (!line) return;
    line->text = text;
    line->control().mark_layout();
}
void Collapsing::set_open(bool on) {
    open_ = on;
    if (VBox *inside = part<VBox>(ui(), body_)) inside->control().set_visible(on);
}
void Collapsing::toggle() {
    set_open(!open_);
    call(on_change, open_);
}
void Collapsing::describe(Fields &f) {
    std::string text = text_;
    bool open = open_;
    f.text("text", text);
    f.flag("open", open);
    if (f.single()) {
        if (text != text_) set_text(text);
        if (open != open_) set_open(open);
        return;
    }
    Vector<Widget *> list;
    VBox *inside = part<VBox>(ui(), body_);
    if (!f.reading() && inside) list = inside->children();
    f.widgets("children", list);
    if (!f.reading()) return;
    set_text(text);
    set_open(open);
    for (Widget *w : list) inside->add_child(*w);
}

// ---- a window inside a window ----

namespace {
InnerWindow *first_window = nullptr;
constexpr int highest_z = 800;    // below the dialogs and menus
}  // namespace

InnerEdge::InnerEdge(Ui &ui, int x, int y) : Is(ui, LayoutKind::place, "DockGrip"), dx(x), dy(y) {
    control().set_cursor(y == 0   ? Cursor::resize_ew
                         : x == 0 ? Cursor::resize_ns
                         : x == y ? Cursor::resize_nwse
                                  : Cursor::resize_nesw);
    control().set_z(x != 0 && y != 0 ? 2 : 1);
}
bool InnerEdge::on_event(const ControlEvent &e) {
    Widget *up = parent();
    InnerWindow *box = up ? up->as<InnerWindow>() : nullptr;
    if (!box) return false;
    const auto pos = finlet::as<basic::Vec2>(e.pos);
    if (e.kind == ControlEventKind::down && left(e)) {
        grab_ = pos;
        box->bring_to_front();
        return true;
    }
    if (e.kind == ControlEventKind::drag && left(e)) {
        box->pull(dx, dy, pos.x - grab_.x, pos.y - grab_.y);
        return true;
    }
    return e.kind == ControlEventKind::up || e.kind == ControlEventKind::drag_start || e.kind == ControlEventKind::click;
}

FrameButton::FrameButton(Ui &ui, bool close) : Is(ui, LayoutKind::place, "FrameButton"), closes(close) {
    if (close) control().set_classes("close");
    control().set_z(1);
}
bool FrameButton::on_event(const ControlEvent &e) {
    Widget *up = parent();
    InnerWindow *box = up ? up->as<InnerWindow>() : nullptr;
    if (!box) return false;
    const bool taken = e.kind == ControlEventKind::down || e.kind == ControlEventKind::up ||
                       e.kind == ControlEventKind::click || e.kind == ControlEventKind::drag_start ||
                       e.kind == ControlEventKind::drag;
    if (e.kind == ControlEventKind::down) {
        box->bring_to_front();
    } else if (e.kind == ControlEventKind::click && left(e)) {
        if (!closes) box->fold(!box->folded());
        else call(box->on_close);
    }
    return taken;
}
void FrameButton::paint(Painter &p) {
    Widget *up = parent();
    InnerWindow *box = up ? up->as<InnerWindow>() : nullptr;
    const float w = width(), h = height();
    if (!box || w < 1.0f) return;    // not wanted
    if (const Color back = color("background"); !nothing(back)) {
        // Round where the window is.
        const float r = std::max(box->number("radius") - 1.0f, 0.0f);
        if (box->last_button() == this && r > 0.0f) {
            p.fill_rect(rect(0.0f, 0.0f, w, h), back, r);
            p.fill_rect(rect(0.0f, 0.0f, w - r, h), back);
            if (!box->folded()) p.fill_rect(rect(0.0f, r, w, h - r), back);
        } else {
            p.fill_rect(rect(0.0f, 0.0f, w, h), back);
        }
    }
    const Color ink = color("text_color", box->title_color());
    const float x = w * 0.5f, y = h * 0.5f;
    if (closes) draw_cross(p, vec2(x, y), 4.5f, ink);
    else if (box->folded()) p.stroke_rect(rect(x - 4.5f, y - 4.5f, 9.0f, 9.0f), 1.0f, ink, 1.5f);
    else p.fill_rect(rect(x - 5.0f, y, 10.0f, 1.0f), ink);
}

InnerWindow::InnerWindow(Ui &ui, std::string_view title, const InnerWindowOptions &o)
    : Is(ui, LayoutKind::custom, "InnerWindow"), title_(title), height_(o.height), collapsible_(o.collapsible) {
    control().set_position(vec2(o.x, o.y));
    control().set_size(vec2(o.width, o.height));
    control().set_z(next_front());
    InnerWindow **end = &first_window;
    while (*end) end = &(*end)->next_;
    *end = this;
    VBox &inside = add<VBox>();
    body_ = inside.id();
    inside->set_padding(edges(8.0f, 8.0f, 8.0f, 8.0f));
    inside->set_clips(true);
    buttons_[0] = add<FrameButton>(false).id();
    buttons_[1] = add<FrameButton>(true).id();
    set_resizable(o.resizable);
}
VBox &InnerWindow::body() const noexcept { return *part<VBox>(ui(), body_); }
void InnerWindow::gone() {
    for (InnerWindow **w = &first_window; *w; w = &(*w)->next_)
        if (*w == this) {
            *w = next_;
            break;
        }
}
void InnerWindow::set_title(std::string_view title) {
    title_ = title;
    mark();
}
void InnerWindow::set_content(Widget &content) {
    VBox *inside = part<VBox>(ui(), body_);
    if (!inside || !inside->add_child(content)) return;
    content->set_grow(1.0f);
}
void InnerWindow::set_resizable(bool on) {
    if (on == resizable()) return;
    if (!on) {
        for (ControlId edge : edges_)
            if (InnerEdge *e = part<InnerEdge>(ui(), edge)) e->destroy();
        edges_.clear();
        return;
    }
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            InnerEdge &edge = add<InnerEdge>(dx, dy);
            edge->set_visible(!folded_);
            edges_.push_back(edge.id());
        }
}
void InnerWindow::set_collapsible(bool on) {
    collapsible_ = on;
    mark();
}
int InnerWindow::front_z() const noexcept {
    int z = 0;
    for (const InnerWindow *w = first_window; w; w = w->next_)
        if (&w->ui() == &ui() && w->alive()) z = std::max(z, static_cast<int>(w->control().z()));
    return z;
}
/* A z over all of them. When they are high, they are numbered anew, in their order. */
int InnerWindow::next_front() {
    int front = front_z();
    if (front >= highest_z) {
        Vector<InnerWindow *> order;
        for (InnerWindow *w = first_window; w; w = w->next_)
            if (&w->ui() == &ui() && w->alive()) order.push_back(w);
        std::stable_sort(order.begin(), order.end(),
                         [](const InnerWindow *a, const InnerWindow *b) { return a->control().z() < b->control().z(); });
        front = 0;
        for (InnerWindow *w : order) w->control().set_z(++front);
    }
    return front + 1;
}
void InnerWindow::bring_to_front() {
    if (alive() && control().z() != front_z()) control().set_z(next_front());
}
const FrameButton *InnerWindow::last_button() const noexcept { return part<FrameButton>(ui(), buttons_[on_close ? 1 : 0]); }
Color InnerWindow::title_color() const {
    if (!alive()) return rgba8(0, 0, 0, 0);
    if (control().z() == front_z()) return look("bar").color;
    return color_of(control(), "text_color", rgba8(0, 0, 0, 0), "bar", state::disabled);
}
float InnerWindow::buttons_width() const {
    const int n = (collapsible_ ? 1 : 0) + (on_close ? 1 : 0);
    return static_cast<float>(n) * std::nearbyint(bar_height() * 1.3f);
}
Vec2 InnerWindow::measure(std::optional<float>) {
    const TextBox how = look("bar");
    const float w = ui().fonts().width(how.font, how.size, title_) + 24.0f + buttons_width();
    VBox *inside = part<VBox>(ui(), body_);
    if (folded_ || !inside) return vec2(w, bar_height());
    const auto body = finlet::as<basic::Vec2>(inside->control().min_size());
    return vec2(std::max(w, body.x), bar_height() + body.y);
}
/* The nearest place where all of it is in its parent, or its title if it is too big. */
basic::Vec2 InnerWindow::inside(float x, float y) const {
    const Control *up = control().parent();
    if (!up) return {x, y};
    const auto room = finlet::as<basic::Rect>(up->rect());
    return {std::max(std::min(x, room.w - width()), 0.0f), std::max(std::min(y, room.h - height()), 0.0f)};
}
void InnerWindow::place(Rect content) {
    const auto in = finlet::as<basic::Rect>(content);
    const auto now = finlet::as<basic::Rect>(control().rect());
    Tree &tree = ui().tree();
    const basic::Vec2 to = inside(now.x, now.y);
    if (std::fabs(to.x - now.x) < 0.01f && std::fabs(to.y - now.y) < 0.01f) {
        put_back_ = false;
    } else if (!put_back_) {    // (once: in a row or a column it has no place of its own)
        put_back_ = true;
        control().set_position(vec2(to.x, to.y));
        tree.place_rounded(control(), rect(to.x, to.y, now.w, now.h));
    }
    const float top = bar_height();
    if (VBox *body = part<VBox>(ui(), body_))
        tree.place_rounded(body->control(), rect(in.x, in.y + top, in.w, std::max(in.h - top, 0.0f)));
    // Beside the border, from the right.
    const float each = std::nearbyint(top * 1.3f), high = folded_ ? top - 2.0f : top - 1.0f;
    float right = in.x + in.w - 1.0f;
    for (int i : {1, 0}) {
        const bool wanted = i == 1 ? static_cast<bool>(on_close) : collapsible_;
        const float w = wanted ? each : 0.0f;
        right -= w;
        if (FrameButton *b = part<FrameButton>(ui(), buttons_[i]))
            tree.place_rounded(b->control(), rect(right, in.y + 1.0f, w, wanted ? high : 0.0f));
    }
    for (ControlId edge : edges_) {
        InnerEdge *e = part<InnerEdge>(ui(), edge);
        if (!e) continue;
        constexpr float corner = 2.0f * edge_width;
        const float far_x = in.x + in.w, far_y = in.y + in.h;
        Rect r;
        if (e->dx != 0 && e->dy != 0) {
            r = rect(e->dx < 0 ? in.x : far_x - corner, e->dy < 0 ? in.y : far_y - corner, corner, corner);
        } else if (e->dx != 0) {
            r = rect(e->dx < 0 ? in.x : far_x - edge_width, in.y, edge_width, in.h);
        } else {    // (the upper one leaves the title bar to moving)
            const float thick = e->dy < 0 ? 3.0f : edge_width;
            r = rect(in.x, e->dy < 0 ? in.y : far_y - thick, in.w, thick);
        }
        tree.place_rounded(e->control(), r);
    }
}
void InnerWindow::pull(int dx, int dy, float by_x, float by_y) {
    if (!alive()) return;
    const auto now = finlet::as<basic::Rect>(control().rect());
    float w = std::max(now.w + by_x * static_cast<float>(dx), std::max(buttons_width() + 40.0f, 80.0f));
    float h = std::max(now.h + by_y * static_cast<float>(dy), bar_height() + 24.0f);
    if (const Control *up = control().parent()) {
        const auto room = finlet::as<basic::Rect>(up->rect());
        w = std::min(w, dx < 0 ? now.x + now.w : std::max(room.w - now.x, now.w));
        h = std::min(h, dy < 0 ? now.y + now.h : std::max(room.h - now.y, now.h));
    }
    auto at = finlet::as<basic::Vec2>(control().position());
    if (dx < 0) at.x = now.x + now.w - w;
    if (dy < 0) at.y = now.y + now.h - h;
    control().set_position(vec2(at.x, at.y));
    control().set_size(vec2(w, h));
}
void InnerWindow::fold(bool on) {
    if (on == folded_ || !alive()) return;
    const auto asked = finlet::as<basic::Vec2>(control().size());
    const float w = width() > 0.0f ? width() : asked.x;    // (not laid out yet: as asked)
    if (on) height_ = asked.y;
    folded_ = on;
    if (VBox *inside = part<VBox>(ui(), body_)) inside->control().set_visible(!on);
    for (ControlId edge : edges_)
        if (InnerEdge *e = part<InnerEdge>(ui(), edge)) e->control().set_visible(!on);
    control().set_size(vec2(w, on ? 0.0f : height_));
    mark();
}
bool InnerWindow::on_event(const ControlEvent &e) {
    const auto pos = finlet::as<basic::Vec2>(e.pos);
    const bool own = e.target == id();
    if (e.kind == ControlEventKind::down) {
        bring_to_front();
        if (!own || !left(e)) return own;
        moving_ = pos.y < bar_height();
        moved_ = false;
        grab_ = pos;
        return true;
    }
    if (!own) return false;
    if (e.kind == ControlEventKind::drag && moving_) {
        const auto now = finlet::as<basic::Rect>(control().rect());
        const basic::Vec2 to = inside(now.x + pos.x - grab_.x, now.y + pos.y - grab_.y);
        control().set_position(vec2(to.x, to.y));
        moved_ = true;
        return true;
    }
    if (e.kind == ControlEventKind::up || e.kind == ControlEventKind::cancel) {
        moving_ = false;
        return true;
    }
    if (e.kind == ControlEventKind::click && left(e) && pos.y < bar_height()) {
        if (collapsible_ && e.clicks == 2 && !moved_) fold(!folded_);
        return true;
    }
    return e.kind == ControlEventKind::drag_start || e.kind == ControlEventKind::click;
}
void InnerWindow::paint(Painter &p) {
    const float w = width(), h = height(), top = bar_height(), r = number("radius");
    p.box(control(), bounds(), style_name("shadow"));
    // The grounds end under the border, so that only that makes the edge.
    const float line = number("border_width"), by = line * 0.5f, wide = std::max(w - line, 0.0f);
    const Color bar = color("background", rgba8(0, 0, 0, 0), "bar");
    if (folded_) {
        p.fill_rect(rect(by, by, wide, h - line), bar, r - by);
    } else {
        p.fill_rect(rect(by, by, wide, h - line), color("background"), r - by);
        p.fill_rect(rect(by, by, wide, top - by), bar, r - by);
        p.fill_rect(rect(by, top - r, wide, r), bar);
    }
    p.stroke_rect(rect(0.0f, 0.0f, w, h), line, color("border_color"), r);
    TextBox how = shortened(look("bar"));
    how.color = title_color();
    p.text(title_, rect(12.0f, 0.0f, std::max(w - 20.0f - buttons_width(), 0.0f), top), how);
}
void InnerWindow::describe(Fields &f) {
    f.leave_out("width");    // (with the height: the window reads them, as a folded one keeps its own)
    f.leave_out("z_index");
    std::string title = title_;
    bool sizable = resizable(), folds = collapsible_, folded = folded_;
    auto size = finlet::as<basic::Vec2>(control().size());
    if (folded_) size.y = height_;
    f.text("title", title);
    f.flag("resizable", sizable);
    f.flag("collapsible", folds);
    f.flag("folded", folded);
    f.number("width", size.x);
    f.number("height", size.y);
    if (f.single()) {
        if (title != title_) set_title(title);
        set_resizable(sizable);
        if (folds != collapsible_) set_collapsible(folds);
        fold(folded);
        if (f.reading() && f.has("width") && !control().set_size(vec2(size.x, static_cast<float>(control().size().y))))
            return f.fail("width", "a control cannot have that");
        if (f.reading() && f.has("height")) {
            if (!folded_ && !control().set_size(vec2(static_cast<float>(control().size().x), size.y)))
                return f.fail("height", "a control cannot have that");
            height_ = size.y;
        }
        return;
    }
    Vector<Widget *> list;
    if (VBox *inside = part<VBox>(ui(), body_); inside && !f.reading()) list = inside->children();
    f.widgets("children", list);
    if (!f.reading() || f.failed()) return;
    set_title(title);
    set_resizable(sizable);
    set_collapsible(folds);
    if (!control().set_size(vec2(size.x, size.y))) return f.fail("width", "a control cannot have that");
    height_ = size.y;
    if (f.has("children")) {    // one thing fills the body: more of them are in a column
        Widget &content = list.size() == 1 ? *list[0] : make<VBox>(ui());
        if (list.size() != 1)
            for (Widget *w : list) content.add_child(*w);
        set_content(content);
    }
    fold(folded);
}

// ---- bigger and smaller ----

ZoomView::ZoomView(Ui &ui, Widget *content, double zoom, double from, double to)
    : Is(ui, LayoutKind::custom, "ZoomView"), least(from), most(to), zoom_(zoom) {
    control().set_clips(true);
    if (content) set_content(*content);
}
Control *ZoomView::shown() const noexcept {
    return alive() && !control().children().empty() ? control().children().front() : nullptr;
}
void ZoomView::set_content(Control &content) {
    Control *old = shown();
    if (!alive() || old == &content || !ui().tree().add_child(control(), content, 0)) return;
    if (old) ui().tree().destroy(*old);
    content.set_pivot(vec2(0.0f, 0.0f));
    content.set_scale(static_cast<float>(zoom_));
}
void ZoomView::moved() {
    if (Control *c = shown()) c->set_scale(static_cast<float>(zoom_));
    mark();
}
void ZoomView::move_view(double x, double y) {
    view_x_ = x;
    view_y_ = y;
    moved();
}
void ZoomView::zoom_at(double zoom, double x, double y) {
    const double z = std::min(std::max(zoom, least), most);
    if (!(z > 0.0) || !(zoom_ > 0.0)) return;
    view_x_ = x - (x - view_x_) * z / zoom_;
    view_y_ = y - (y - view_y_) * z / zoom_;
    zoom_ = z;
    moved();
}
void ZoomView::place(Rect) {
    Control *c = shown();
    if (!c) return;
    const auto size = finlet::as<basic::Vec2>(c->min_size());
    ui().tree().place_rounded(*c,
                              rect(static_cast<float>(view_x_), static_cast<float>(view_y_), size.x, size.y));
}
bool ZoomView::on_event(const ControlEvent &e) {
    const auto pos = finlet::as<basic::Vec2>(e.pos);
    if (e.kind == ControlEventKind::wheel) {
        const float dy = finlet::as<basic::Vec2>(e.delta).y;
        if (e.mods & mod_shift) move_view(view_x_ + dy * 40.0, view_y_);
        else zoom_at(zoom_ * std::pow(1.15, dy), pos.x, pos.y);
        return true;
    }
    if (e.kind == ControlEventKind::down && (left(e) || e.button == PointerButton::middle)) {
        panning_ = true;
        last_ = pos;
        return true;
    }
    // Only a press that came here moves the view: not one that a widget inside took.
    if (e.kind == ControlEventKind::drag) {
        if (!panning_) return false;
        const basic::Vec2 by = {pos.x - last_.x, pos.y - last_.y};
        last_ = pos;
        move_view(view_x_ + by.x, view_y_ + by.y);
        return true;
    }
    if (e.kind == ControlEventKind::drag_start) return panning_;
    if (e.kind == ControlEventKind::cancel || e.kind == ControlEventKind::up) panning_ = false;
    return e.kind == ControlEventKind::up || e.kind == ControlEventKind::click;
}
void ZoomView::describe(Fields &f) {
    double zoom = zoom_, x = view_x_, y = view_y_;
    f.number("zoom", zoom);
    f.number("least", least);
    f.number("most", most);
    f.number("view_x", x);
    f.number("view_y", y);
    if (!f.reading() && !f.single()) return f.children(*this);
    if (!(zoom > 0.0)) return f.fail("zoom", "a zoom is above 0");
    if (f.single()) {
        if (!f.reading() || (zoom == zoom_ && x == view_x_ && y == view_y_)) return;
        zoom_ = zoom;
        return move_view(x, y);
    }
    zoom_ = zoom;
    Vector<Widget *> inside;
    f.widgets("children", inside);
    // One thing is shown: more of them are in a column.
    Widget &content = inside.size() == 1 ? *inside[0] : make<VBox>(ui());
    if (inside.size() != 1)
        for (Widget *w : inside) content.add_child(*w);
    set_content(content);
    move_view(x, y);
}

}  // namespace finlet
