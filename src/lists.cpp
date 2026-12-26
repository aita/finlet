#include "finlet/lists.hpp"

#include <algorithm>
#include <cmath>

#include "finlet/form.hpp"

namespace finlet {

namespace {

/* The row at a height, from -1 above the first. */
int row_at(float y, float height) noexcept {
    if (!(y >= 0.0f) || !(height > 0.0f)) return -1;
    return static_cast<int>(std::min(std::floor(y / height), 1.0e9f));
}
TextBox row_look(const Widget &rows, StateMask states) {
    DrawList none;
    TextBox t = Painter(none, rows.ui().fonts()).text_style(rows.control(), {}, states);
    t.y = TextAlign::center;
    t.overflow = TextOverflow::ellipsis;
    return t;
}

}  // namespace

ListRows::ListRows(Ui &ui) : Is(ui, LayoutKind::place, "ListRow") {}
ListView *ListRows::view() const noexcept {
    Widget *up = parent();
    return up ? up->as<ListView>() : nullptr;
}
Vec2 ListRows::measure(std::optional<float>) {
    ListView *v = view();
    if (!v) return vec2(0.0f, 0.0f);
    return vec2(v->row_width(), static_cast<float>(v->count()) * v->row_height);
}
bool ListRows::on_event(const ControlEvent &e) {
    ListView *v = view();
    return v && v->rows_event(e);
}
void ListRows::paint(Painter &p) {
    ListView *v = view();
    if (!v || !(v->row_height > 0.0f)) return;
    const float top = finlet::as<basic::Vec2>(v->control().scroll_offset()).y;
    const float view = finlet::as<basic::Vec2>(v->control().view_size()).y;
    const float rh = v->row_height, w = width();
    const int first = std::max(row_at(top, rh), 0);
    const int last = std::min(row_at(top + view, rh) + 1, v->count());
    const StateMask selected = ui().styles().declare_state("selected"), current = ui().styles().declare_state("current");
    const bool focused = v->control().states() & state::focus;
    for (int i = first; i < last; ++i) {
        StateMask states = state::none;
        if (v->is_selected(i)) states |= selected;
        if (i == v->current_ && focused) states |= current;
        const Rect r = rect(0.0f, static_cast<float>(i) * rh, w, rh);
        p.box(control(), r, {}, states);
        v->draw_row(p, i, r, states);
    }
    if (v->drop_at_ >= 0)
        p.fill_rect(rect(0.0f, static_cast<float>(v->drop_at_) * rh - 1.0f, w, 2.0f),
                    color("text_color", rgba8(255, 255, 255, 255)));
}

ListView::ListView(Ui &ui, Vector<std::string> rows_of_text, float height)
    : Is(ui), items(std::move(rows_of_text)), row_height(height) {
    set_type("ListView");
    control().set_focusable(true);
    rows_ = add<ListRows>().id();
}
ListRows &ListView::rows() const noexcept { return *static_cast<ListRows *>(Widget::of(ui().tree().get(rows_))); }
void ListView::draw_row(Painter &p, int i, Rect r, StateMask states) {
    const auto in = finlet::as<basic::Rect>(r);
    p.text(items[static_cast<std::size_t>(i)], rect(in.x + 6.0f, in.y, std::max(in.w - 12.0f, 0.0f), in.h),
           row_look(rows(), states));
}
void ListView::refresh() {
    const int n = count();
    std::erase_if(selection_, [n](int i) { return i >= n; });
    current_ = std::min(current_, n - 1);
    if (Control *c = ui().tree().get(rows_)) c->mark_layout();
}
bool ListView::is_selected(int i) const noexcept { return std::binary_search(selection_.begin(), selection_.end(), i); }
void ListView::set_selected(int i) {
    selection_.clear();
    if (i >= 0 && i < count()) selection_.push_back(i);
    current_ = i;
    mark_ = i;
}
void ListView::choose(int i, bool keep, bool extend) {
    if (i < 0 || i >= count()) return;
    Vector<int> chosen;
    if (extend && multiple && mark_ >= 0) {
        for (int k = std::min(i, mark_); k <= std::min(std::max(i, mark_), count() - 1); ++k) chosen.push_back(k);
    } else if (keep && multiple) {
        chosen = selection_;
        const auto at = std::lower_bound(chosen.begin(), chosen.end(), i);
        if (at != chosen.end() && *at == i) chosen.erase(at);
        else chosen.insert(at, i);
        mark_ = i;
    } else {
        chosen.push_back(i);
        mark_ = i;
    }
    current_ = i;
    reveal_row(i);
    if (chosen == selection_) return;
    selection_ = std::move(chosen);
    call(on_select, i);
}
void ListView::reveal_row(int i) {
    if (!alive()) return;
    const auto at = finlet::as<basic::Vec2>(control().scroll_offset());
    const float view = finlet::as<basic::Vec2>(control().view_size()).y;
    const float top = static_cast<float>(i) * row_height;
    if (top < at.y) control().scroll_to(vec2(at.x, top));
    else if (top + row_height > at.y + view) control().scroll_to(vec2(at.x, top + row_height - view));
}
void ListView::activate(int i) {
    if (i >= 0 && i < count()) call(on_activate, i);
}
void ListView::press_row(int i, float, const ControlEvent &e) {
    choose(i, e.mods & mod_primary, e.mods & mod_shift);
}
bool ListView::rows_event(const ControlEvent &e) {
    const auto pos = finlet::as<basic::Vec2>(e.pos);
    const int i = row_at(pos.y, row_height);
    const bool by_left = e.button == PointerButton::left;
    if (e.kind == ControlEventKind::down && (by_left || e.button == PointerButton::right)) {
        ui().router().focus(control());
        skip_activate_ = false;
        if (by_left || !is_selected(i)) press_row(i, pos.x, e);
        if (!alive()) return true;
        dragged_ = by_left && i < count() ? i : -1;
        return by_left;
    }
    if (e.kind == ControlEventKind::click && by_left) {
        if (on_pick && i >= 0 && i < count()) call(on_pick, i);
        else if (e.clicks == 2 && i < count() && !skip_activate_) activate(i);
        return true;
    }
    if (e.kind == ControlEventKind::drag && on_move && dragged_ >= 0) {
        if (std::fabs(pos.y - finlet::as<basic::Vec2>(e.start).y) > 4.0f)
            drop_at_ = std::min(std::max(row_at(pos.y + row_height * 0.5f, row_height), 0), count());
        return true;
    }
    if (e.kind == ControlEventKind::drag_start && on_move) return true;
    if (e.kind == ControlEventKind::up || e.kind == ControlEventKind::cancel) {
        int to = drop_at_;
        const int from = dragged_;
        drop_at_ = dragged_ = -1;
        if (e.kind == ControlEventKind::up && to >= 0 && from >= 0 && on_move) {
            if (to > from) --to;
            if (to != from) call(on_move, from, to);
        }
        return true;
    }
    return false;
}
bool ListView::on_event(const ControlEvent &e) {
    if (e.kind == ControlEventKind::confirm) {
        activate(current_);
        return true;
    }
    if (e.kind != ControlEventKind::key) return false;
    const float view = finlet::as<basic::Vec2>(control().view_size()).y;
    const int page = std::max(row_at(view, row_height) - 1, 1), n = count();
    if (e.key == Key::a && e.mods & mod_primary && multiple) {
        Vector<int> all;
        for (int i = 0; i < n; ++i) all.push_back(i);
        if (all != selection_) {
            selection_ = std::move(all);
            call(on_select, std::max(current_, 0));
        }
        return true;
    }
    int by = 0;
    switch (e.key) {
    case Key::up: by = -1; break;
    case Key::down: by = 1; break;
    case Key::page_up: by = -page; break;
    case Key::page_down: by = page; break;
    case Key::home: by = -n; break;
    case Key::end: by = n; break;
    default: break;
    }
    if (by == 0 || n <= 0) return false;
    choose(std::min(std::max(current_ + by, 0), n - 1), false, e.mods & mod_shift);
    return true;
}
void ListView::describe(Fields &f) {
    int chosen = selected();
    f.texts("items", items);
    f.whole("selected", chosen);
    f.flag("multiple", multiple);
    f.number("row_height", row_height);
    if (!f.reading()) return;
    if (!(row_height > 0.0f)) return f.fail("row_height", "a row is higher than 0");
    set_selected(chosen);
    refresh();
}

// ---- trees ----

TreeNodeRef tree_node(std::string_view text, Vector<TreeNodeRef> children, bool open) {
    TreeNodeRef n = std::make_shared<TreeNode>();
    n->text = text;
    n->children = std::move(children);
    n->open = open;
    return n;
}

TreeView::TreeView(Ui &ui, Vector<TreeNodeRef> roots, float height)
    : Is(ui, Vector<std::string>(), height), nodes(std::move(roots)) {
    set_type("TreeView");
    collect(nodes, 0);
}
void TreeView::collect(const Vector<TreeNodeRef> &list, int depth) {
    for (const TreeNodeRef &n : list) {
        shown_.push_back(n);
        depths_.push_back(depth);
        if (n->open) collect(n->children, depth + 1);
    }
}
void TreeView::refresh() {
    const TreeNodeRef chosen = selected_node();
    shown_.clear();
    depths_.clear();
    collect(nodes, 0);
    set_selected_node(chosen);
    ListView::refresh();
}
TreeNodeRef TreeView::selected_node() const {
    const int i = selected();
    return i >= 0 && i < count() ? shown_[static_cast<std::size_t>(i)] : nullptr;
}
void TreeView::set_selected_node(const TreeNodeRef &node) {
    set_selected(-1);
    for (std::size_t i = 0; i < shown_.size(); ++i)
        if (shown_[i] == node) set_selected(static_cast<int>(i));
}
void TreeView::set_open(const TreeNodeRef &node, bool on) {
    if (node->open == on) return;
    node->open = on;
    refresh();
}
void TreeView::press_row(int i, float x, const ControlEvent &e) {
    if (i >= 0 && i < count()) {
        const TreeNodeRef node = shown_[static_cast<std::size_t>(i)];
        const float left = static_cast<float>(depth(i)) * indent();
        if (!node->children.empty() && x >= left && x < left + 20.0f) {
            skip_activate_ = true;    // two clicks on the arrow open and close: they do not activate
            set_open(node, !node->open);
            return;
        }
    }
    ListView::press_row(i, x, e);
}
void TreeView::activate(int i) {
    if (i >= 0 && i < count()) {
        const TreeNodeRef node = shown_[static_cast<std::size_t>(i)];
        if (!node->children.empty()) set_open(node, !node->open);
    }
    ListView::activate(i);
}
bool TreeView::on_event(const ControlEvent &e) {
    int i = current();
    if (e.kind != ControlEventKind::key || (e.key != Key::left && e.key != Key::right) || i < 0 || i >= count())
        return ListView::on_event(e);
    const TreeNodeRef node = shown_[static_cast<std::size_t>(i)];
    if (e.key == Key::right) {
        if (!node->children.empty() && !node->open) set_open(node, true);
        else if (!node->children.empty()) choose(i + 1);
    } else if (node->open && !node->children.empty()) {
        set_open(node, false);
    } else {
        const int under = depth(i);
        while (i > 0 && depth(i) >= under) --i;
        if (depth(i) < under) choose(i);
    }
    return true;
}
void TreeView::draw_row(Painter &p, int i, Rect r, StateMask states) {
    const TreeNode &node = *shown_[static_cast<std::size_t>(i)];
    const TextBox how = row_look(rows(), states);
    const auto in = finlet::as<basic::Rect>(r);
    const float x = in.x + static_cast<float>(depth(i)) * indent();
    if (!node.children.empty()) {
        const float cx = x + 10.0f, cy = in.y + in.h * 0.5f;
        if (node.open) {
            const Vec2 points[] = {vec2(cx - 4.0f, cy - 2.0f), vec2(cx + 4.0f, cy - 2.0f), vec2(cx, cy + 3.0f)};
            p.fill_convex(points, how.color);
        } else {
            const Vec2 points[] = {vec2(cx - 2.0f, cy - 4.0f), vec2(cx + 3.0f, cy), vec2(cx - 2.0f, cy + 4.0f)};
            p.fill_convex(points, how.color);
        }
    }
    p.text(node.text, rect(x + 20.0f, in.y, std::max(in.w - x - 24.0f, 0.0f), in.h), how);
}

namespace {
void describe_nodes(Fields &f, Vector<TreeNodeRef> &nodes) {
    if (!f.reading() && nodes.empty()) return;
    f.objects("nodes", nodes.size(), [&](std::size_t i, Fields &one) {
        if (one.reading()) nodes.push_back(std::make_shared<TreeNode>());
        TreeNode &n = *nodes[i];
        one.text("text", n.text);
        if (one.reading() || n.open) one.flag("open", n.open);
        describe_nodes(one, n.children);
    });
}
}  // namespace

void TreeView::describe(Fields &f) {
    describe_nodes(f, nodes);
    f.number("row_height", row_height);
    if (!f.reading()) return;
    if (!(row_height > 0.0f)) return f.fail("row_height", "a row is higher than 0");
    refresh();
}

}  // namespace finlet
