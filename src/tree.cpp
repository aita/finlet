#include <algorithm>
#include <cmath>
#include <new>

#include "finlet/control.hpp"

namespace finlet {

namespace {

bool finite(float v) noexcept { return std::isfinite(v) && std::fabs(v) <= max_length; }
bool length(float v) noexcept { return finite(v) && v >= 0.0f; }
bool limit(float v) noexcept { return length(v) || v == unlimited; }

template <class T>
void remove_one(Vector<T> &v, const T &x) noexcept {
    auto it = std::find(v.begin(), v.end(), x);
    if (it != v.end()) v.erase(it);
}

}  // namespace

// ---- ControlDelegate ----

Vec2 ControlDelegate::content_size(Control &, std::optional<float>) { return vec2(0.0f, 0.0f); }
bool ControlDelegate::height_depends_on_width(Control &) { return false; }
void ControlDelegate::arrange(Control &, Rect) {}
bool ControlDelegate::has_point(Control &c, Vec2 p) {
    const basic::Rect r = as<basic::Rect>(c.rect());
    return contains(basic::Rect{0.0f, 0.0f, r.w, r.h}, p);
}
bool ControlDelegate::event(Control &, const ControlEvent &) { return false; }
void ControlDelegate::destroyed(Control &) {}

// ---- Control ----

Control &Control::root() noexcept {
    Control *c = this;
    while (c->parent_) c = c->parent_;
    return *c;
}

bool Control::inside(const Control &ancestor) const noexcept {
    for (const Control *c = this; c; c = c->parent_)
        if (c == &ancestor) return true;
    return false;
}

bool Control::shown() const noexcept {
    for (const Control *c = this; c; c = c->parent_)
        if (!c->visible_) return false;
    return true;
}

std::size_t Control::paint_order(Vector<Control *> &out) const {
    out.assign(children_.begin(), children_.end());
    std::stable_sort(out.begin(), out.end(), [](const Control *a, const Control *b) { return a->z_ < b->z_; });
    return static_cast<std::size_t>(
        std::count_if(out.begin(), out.end(), [](const Control *c) { return c->z_ < 0; }));
}

bool Control::set_scale(float v) {
    if (!length(v) || v == 0.0f) return false;
    scale_ = v;
    return true;
}

bool Control::set_shift(Vec2 v) {
    const auto p = as<basic::Vec2>(v);
    if (!finite(p.x) || !finite(p.y)) return false;
    shift_ = p;
    return true;
}

bool Control::set_opacity(float v) {
    if (!(v >= 0.0f) || !(v <= 1.0f)) return false;
    opacity_ = v;
    return true;
}

bool Control::set_pivot(Vec2 v) {
    const auto p = as<basic::Vec2>(v);
    if (!finite(p.x) || !finite(p.y)) return false;
    pivot_ = p;
    return true;
}

Transform Control::transform() const noexcept {
    // From the control up: each step puts one more parent's space around it.
    Transform t;
    const Control *c = this;
    for (;; c = c->parent_) {
        const Transform own = Tree::child_transform({}, *c);
        t = {own.scale * t.scale, own.x + own.scale * t.x, own.y + own.scale * t.y};
        if (!c->parent_) break;
    }
    const Transform &r = c->root_transform_;
    return {r.scale * t.scale, r.x + r.scale * t.x, r.y + r.scale * t.y};
}

Rect Control::window_rect() const noexcept {
    const Transform t = transform();
    return finlet::rect(t.x, t.y, rect_.w * t.scale, rect_.h * t.scale);
}

Vec2 Control::to_window(Vec2 p) const noexcept {
    const Transform t = transform();
    const auto v = as<basic::Vec2>(p);
    return vec2(t.x + v.x * t.scale, t.y + v.y * t.scale);
}

Vec2 Control::from_window(Vec2 p) const noexcept {
    const Transform t = transform();
    const auto v = as<basic::Vec2>(p);
    return vec2((v.x - t.x) / t.scale, (v.y - t.y) / t.scale);
}

void Control::mark_layout() noexcept {
    // Inside a control that arranges its children right now, this layout is still to
    // come: only what was measured before the change is stale.
    if (const Control *a = tree_.arranging_; a && this != a && inside(*a)) {
        for (Control *c = this; c != a; c = c->parent_) c->min_pass_ = c->depends_pass_ = c->heights_pass_ = 0;
        return;
    }
    root().dirty_ = true;
}

bool Control::assign_length(float &field, float v) {
    if (!length(v)) return false;
    assign(field, v);
    return true;
}

bool Control::set_position(Vec2 v) {
    auto p = as<basic::Vec2>(v);
    if (!finite(p.x) || !finite(p.y)) return false;
    position_ = p;
    mark_layout();
    return true;
}

bool Control::move_to(Vec2 v) {
    auto p = as<basic::Vec2>(v);
    if (!finite(p.x) || !finite(p.y)) return false;
    if (anchor_) {
        basic::Vec2 moved = add(position_, sub(p, basic::Vec2{rect_.x, rect_.y}));
        if (!finite(moved.x) || !finite(moved.y)) return false;
        position_ = moved;
        mark_layout();
    } else {
        position_ = p;
    }
    rect_.x = p.x;
    rect_.y = p.y;
    return true;
}

bool Control::set_size(Vec2 v) {
    auto s = as<basic::Vec2>(v);
    if (!length(s.x) || !length(s.y)) return false;
    size_ = s;
    rect_.w = s.x;
    rect_.h = s.y;
    mark_layout();
    return true;
}

void Control::set_visible(bool v) {
    if (v == visible_) return;
    visible_ = v;
    mark_layout();
}

bool Control::set_min_size(Vec2 v) {
    auto s = as<basic::Vec2>(v);
    if (!length(s.x) || !length(s.y)) return false;
    if (equal(s, min_)) return true;
    min_ = s;
    mark_layout();
    return true;
}

bool Control::set_max_size(Vec2 v) {
    auto s = as<basic::Vec2>(v);
    if (!limit(s.x) || !limit(s.y)) return false;
    if (equal(s, max_)) return true;
    max_ = s;
    mark_layout();
    return true;
}

bool Control::set_anchor(std::optional<Anchor> v) {
    if (v) {
        for (float x : {v->left, v->top, v->right, v->bottom})
            if (!(x >= 0.0f && x <= 1.0f)) return false;
        if (v->left > v->right || v->top > v->bottom) return false;
    }
    assign(anchor_, v);
    return true;
}

bool Control::set_offset(Edges v) {
    const basic::Edges e{static_cast<float>(v.left), static_cast<float>(v.top), static_cast<float>(v.right),
                         static_cast<float>(v.bottom)};
    for (float x : {e.left, e.top, e.right, e.bottom})
        if (!finite(x)) return false;
    const basic::Edges &o = offset_;
    if (e.left == o.left && e.top == o.top && e.right == o.right && e.bottom == o.bottom) return true;
    offset_ = e;
    mark_layout();
    return true;
}
bool Control::set_grow(float v) { return assign_length(grow_, v); }
bool Control::set_shrink(float v) { return assign_length(shrink_, v); }
bool Control::set_basis(std::optional<float> v) {
    if (v && !length(*v)) return false;
    assign(basis_, v);
    return true;
}
void Control::set_align_self(AlignSelf v) { assign(align_self_, v); }
void Control::set_justify_self(AlignSelf v) { assign(justify_self_, v); }
void Control::set_direction(Direction v) { assign(direction_, v); }
void Control::set_justify(Justify v) { assign(justify_, v); }
void Control::set_align(Align v) { assign(align_, v); }
void Control::set_wrap(bool v) { assign(wrap_, v); }
bool Control::set_columns(std::uint32_t v) {
    if (v == 0) return false;
    assign(columns_, v);
    return true;
}

void Control::set_scroll_axes(bool x, bool y) {
    assign(scrolls_x_, x);
    assign(scrolls_y_, y);
}
bool Control::set_gutter(float v) {
    if (!length(v)) return false;
    assign(gutter_, std::optional<float>(v));
    return true;
}
void Control::clear_gutter() { assign(gutter_, std::optional<float>()); }

basic::Vec2 Control::scroll_limit() const noexcept {
    return {scrolls_x_ ? std::max(0.0f, contents_.x - view_.x) : 0.0f,
            scrolls_y_ ? std::max(0.0f, contents_.y - view_.y) : 0.0f};
}

void Control::scroll_to_end() {
    to_end_ = true;
    mark_layout();
}
bool Control::scroll_to(Vec2 v) {
    auto to = as<basic::Vec2>(v);
    const basic::Vec2 most = scroll_limit();
    if (std::isnan(to.x)) to.x = scroll_.x;
    if (std::isnan(to.y)) to.y = scroll_.y;
    to = {std::clamp(to.x, 0.0f, most.x), std::clamp(to.y, 0.0f, most.y)};
    const basic::Vec2 by = sub(scroll_, to);
    scroll_ = to;
    if (by.x == 0.0f && by.y == 0.0f) return false;
    for (Control *k : children_) {
        k->rect_.x += by.x;
        k->rect_.y += by.y;
    }
    return true;
}

bool Control::reveal(const Control &c) {
    if (&c == this || !c.inside(*this)) return false;
    const basic::Rect box = content_box();
    float left = -box.x, top = -box.y;   // where it is in the view now
    for (const Control *k = &c; k != this; k = k->parent_) {
        left += k->rect_.x;
        top += k->rect_.y;
    }
    // Along one axis: its start in view, and its end too when it fits.
    auto along = [](float at, float extent, float view) {
        if (at < 0.0f) return at;
        if (at + extent > view) return std::min(at, at + extent - view);
        return 0.0f;
    };
    return scroll_to(vec2(scroll_.x + along(left, c.rect_.w, view_.x), scroll_.y + along(top, c.rect_.h, view_.y)));
}

std::optional<Vec2> Control::design_size() const noexcept {
    if (design_.x <= 0.0f) return std::nullopt;
    return as<Vec2>(design_);
}

bool Control::set_design_size(std::optional<Vec2> v) {
    basic::Vec2 d{};
    if (v) {
        d = as<basic::Vec2>(*v);
        if (!length(d.x) || !length(d.y) || d.x == 0.0f || d.y == 0.0f) return false;
    }
    if (equal(d, design_)) return true;
    design_ = d;
    mark_layout();
    return true;
}

void Control::set_scale_mode(ScaleMode v) { assign(scale_mode_, v); }

basic::Rect Control::content_box() const {
    const basic::Edges &in = box().padding;
    return {in.left, in.top, std::max(0.0f, rect_.w - in.left - in.right),
            std::max(0.0f, rect_.h - in.top - in.bottom)};
}

// ---- Tree ----

Tree::~Tree() {
    // (A delegate may destroy, or even make, controls as it hears of these.)
    while (count_ > 0)
        for (std::size_t i = 1; i < slots_.size(); ++i)
            if (Control *c = slots_[i].control; c && !c->parent_ && !c->dying_) destroy_now(*c);
}

Control &Tree::create(LayoutKind kind, ControlDelegate *delegate) {
    std::uint32_t index;
    if (free_slots_.empty()) {
        index = static_cast<std::uint32_t>(slots_.size());
        slots_.push_back({});
    } else {
        index = free_slots_.back();
        free_slots_.pop_back();
    }
    Slot &slot = slots_[index];
    if (++slot.generation == 0) slot.generation = 1;
    void *memory = allocate(sizeof(Control), alignof(Control));
    slot.control = new (memory) Control(*this, {index, slot.generation}, kind, delegate);
    ++count_;
    return *slot.control;
}

Control *Tree::get(ControlId id) const noexcept {
    if (id.none() || id.index >= slots_.size()) return nullptr;
    const Slot &slot = slots_[id.index];
    return slot.generation == id.generation ? slot.control : nullptr;
}

bool Tree::may_change(const Control &c) const noexcept {
    if (&c.tree_ != this || c.dying_ || painting_) return false;
    if (!measuring_) return true;
    if (!arranging_ || &c == arranging_) return false;
    return c.inside(*arranging_) || &const_cast<Control &>(c).root() != &arranging_->root();
}

void Tree::unlink(Control &c) noexcept {
    Control *p = c.parent_;
    if (!p) return;
    remove_one(p->children_, &c);
    c.parent_ = nullptr;
    if (p != arranging_) p->mark_layout();
}

bool Tree::add_child(Control &parent, Control &child, std::size_t index) {
    if (!may_change(child) || parent.inside(child)) return false;
    if (&parent != arranging_ && !may_change(parent)) return false;
    unlink(child);
    auto &kids = parent.children_;
    kids.insert(kids.begin() + static_cast<std::ptrdiff_t>(std::min(index, kids.size())), &child);
    child.parent_ = &parent;
    child.root_transform_ = {};
    child.end_style_loop();
    child.rematch();
    return true;
}

Control *Tree::any() const noexcept {
    if (count_ == 0) return nullptr;
    for (std::size_t i = slots_.size(); i-- > 1;)
        if (slots_[i].control) return slots_[i].control;
    return nullptr;
}

bool Tree::detach(Control &child) {
    if (!may_change(child)) return false;
    unlink(child);
    child.end_style_loop();
    child.rematch();
    child.dirty_ = true;
    return true;
}

bool Tree::destroy(Control &control) {
    if (!may_change(control)) return false;
    destroy_now(control);
    return true;
}

void Tree::destroy_now(Control &top) {
    unlink(top);
    Vector<Control *> gone;
    gone.push_back(&top);
    for (std::size_t i = 0; i < gone.size(); ++i) {   // parents before children
        gone[i]->dying_ = true;
        gone.insert(gone.end(), gone[i]->children_.begin(), gone[i]->children_.end());
    }
    for (Control *c : gone)
        if (c->delegate_) c->delegate_->destroyed(*c);
    if (style_links_) {   // a root that stays may have had its styles from one of these
        ++style_rev_;
        ++style_layout_;
    }
    for (Control *c : gone) free(*c);
}

Transform Tree::child_transform(const Transform &parent, const Control &c) noexcept {
    const float s = c.scale_;
    const float x = c.rect_.x + c.shift_.x + c.pivot_.x * c.rect_.w * (1.0f - s);
    const float y = c.rect_.y + c.shift_.y + c.pivot_.y * c.rect_.h * (1.0f - s);
    return {parent.scale * s, parent.x + parent.scale * x, parent.y + parent.scale * y};
}

Control *Tree::hit_test(Control &root, Vec2 p) {
    if (&root.tree_ != this || root.parent_) return nullptr;
    // A has_point must not change the tree under this walk: refused as in a layout.
    const bool measuring = std::exchange(measuring_, true);
    Control *const arranging = std::exchange(arranging_, nullptr);
    ++pass_;   // (what it may measure was kept from an earlier pass)
    Control *found = hit(root, root.root_transform_, as<basic::Vec2>(p));
    measuring_ = measuring;
    arranging_ = arranging;
    return found;
}

Control *Tree::hit(Control &c, const Transform &parent, basic::Vec2 p) {
    if (!c.visible_ || c.dying_) return nullptr;
    const Transform t = child_transform(parent, c);
    const basic::Vec2 own{(p.x - t.x) / t.scale, (p.y - t.y) / t.scale};
    const bool inside = !c.clips_ || contains(basic::Rect{0.0f, 0.0f, c.rect_.w, c.rect_.h}, own);

    // Front to back: the children of z >= 0, the control, then those behind it.
    // (Sorted only when their z differ, which is rare.)
    std::span<Control *const> kids = c.children_;
    std::size_t behind = 0;
    Vector<Control *> sorted;
    if (std::any_of(kids.begin(), kids.end(), [&](const Control *k) { return k->z_ != kids.front()->z_; })) {
        behind = c.paint_order(sorted);
        kids = sorted;
    } else if (!kids.empty() && kids.front()->z_ < 0) {
        behind = kids.size();
    }
    if (inside)
        for (std::size_t i = kids.size(); i-- > behind;)
            if (Control *found = hit(*kids[i], t, p)) return found;
    if (c.takes_pointer_) {
        const Vec2 q = as<Vec2>(own);
        if (c.delegate_ ? c.delegate_->has_point(c, q) : contains(basic::Rect{0.0f, 0.0f, c.rect_.w, c.rect_.h}, own))
            return &c;
    }
    if (inside)
        for (std::size_t i = behind; i-- > 0;)
            if (Control *found = hit(*kids[i], t, p)) return found;
    return nullptr;
}

void Tree::free(Control &c) noexcept {
    const std::uint32_t index = c.id_.index;
    slots_[index].control = nullptr;
    c.~Control();
    release(&c, sizeof(Control), alignof(Control));
    free_slots_.push_back(index);
    --count_;
}

}  // namespace finlet
