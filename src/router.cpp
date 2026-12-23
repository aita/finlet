#include "finlet/router.hpp"

#include <algorithm>

namespace finlet {

namespace {

/* What ends something a control was already told of: it hears it even when it was
   disabled since. */
bool closes(ControlEventKind k) noexcept { return k == ControlEventKind::exit || k == ControlEventKind::cancel; }

constexpr PointerButton buttons[] = {PointerButton::none, PointerButton::left, PointerButton::right,
                                     PointerButton::middle, PointerButton::x1, PointerButton::x2};

}  // namespace

struct Router::Busy {
    bool &flag;
    explicit Busy(bool &f) noexcept : flag(f) { flag = true; }
    ~Busy() { flag = false; }
    Busy(const Busy &) = delete;
    Busy &operator=(const Busy &) = delete;
};

// ---- windows and their roots ----

void Router::set_window_size(WindowId window, Vec2 size) {
    for (Size &s : sizes_) {
        if (s.window == window) {
            s.size = as<basic::Vec2>(size);
            return;
        }
    }
    sizes_.push_back({window, as<basic::Vec2>(size)});
}

Vec2 Router::window_size(WindowId window) const noexcept {
    for (const Size &s : sizes_)
        if (s.window == window) return as<Vec2>(s.size);
    return vec2(0.0f, 0.0f);
}

bool Router::add_root(Control &root, WindowId window) {
    if (&root.tree() != &tree_ || root.parent()) return false;
    std::erase_if(roots_, [&](const Root &r) { return r.id == root.id() || !tree_.get(r.id); });
    roots_.push_back({root.id(), window});
    return true;
}

bool Router::remove_root(const Control &root) {
    return std::erase_if(roots_, [&](const Root &r) { return r.id == root.id(); }) > 0;
}

void Router::forget_window(WindowId window) {
    drop_presses(window);
    Vector<std::uint64_t> ids;
    for (const Pointer &p : pointers_)
        if (p.window == window) ids.push_back(p.id);
    for (std::uint64_t id : ids) {
        leave(id);
        std::erase_if(pointers_, [&](const Pointer &p) {
            return p.id == id && p.window == window && p.presses.empty() && p.hover.none();
        });
    }
    std::erase_if(roots_, [&](const Root &r) { return r.window == window; });
    std::erase_if(sizes_, [&](const Size &s) { return s.window == window; });
}

Vector<Control *> Router::roots(WindowId window) const {
    Vector<Control *> out;
    for (const Root &r : roots_) {
        if (r.window != window) continue;
        if (Control *c = tree_.get(r.id); c && !c->parent()) out.push_back(c);
    }
    std::stable_sort(out.begin(), out.end(), [](const Control *a, const Control *b) { return a->z() < b->z(); });
    return out;
}

Control *Router::modal(WindowId window) const {
    const Vector<Control *> all = roots(window);
    for (std::size_t i = all.size(); i-- > 0;)
        if (all[i]->modal() && all[i]->visible()) return all[i];
    return nullptr;
}

bool Router::shows(Control &control) const noexcept {
    if (&control.tree() != &tree_) return false;
    const ControlId top = control.root().id();
    return std::any_of(roots_.begin(), roots_.end(), [&](const Root &r) { return r.id == top; });
}

bool Router::layout(WindowId window) {
    // (By id: a control arranging its children may show or destroy roots.)
    Vector<ControlId> ids;
    for (const Control *c : roots(window)) ids.push_back(c->id());
    const Vec2 size = window_size(window);
    bool any = false;
    for (ControlId id : ids)
        if (Control *c = tree_.get(id); c && !c->parent()) any = tree_.layout(*c, size) || any;
    return any;
}

// ---- looking things up ----

Router::Pointer *Router::find(std::uint64_t pointer) noexcept {
    for (Pointer &p : pointers_)
        if (p.id == pointer) return &p;
    return nullptr;
}
const Router::Pointer *Router::find(std::uint64_t pointer) const noexcept {
    for (const Pointer &p : pointers_)
        if (p.id == pointer) return &p;
    return nullptr;
}

Router::Press *Router::find(Pointer &p, PointerButton button) noexcept {
    for (Press &x : p.presses)
        if (x.button == button) return &x;
    return nullptr;
}

Control *Router::live(ControlId id) const noexcept {
    Control *c = tree_.get(id);
    return c && shows(*c) ? c : nullptr;
}

Control *Router::hit_test(WindowId window, Vec2 p) const {
    if (Control *m = modal(window)) return tree_.hit_test(*m, p);
    const Vector<Control *> all = roots(window);
    for (std::size_t i = all.size(); i-- > 0;)
        if (Control *found = tree_.hit_test(*all[i], p)) return found;
    return nullptr;
}

Control *Router::hovered(std::uint64_t pointer) const noexcept {
    const Pointer *p = find(pointer);
    return p ? live(p->hover) : nullptr;
}

bool Router::is_hovered(const Control &control) const noexcept {
    return std::any_of(pointers_.begin(), pointers_.end(), [&](const Pointer &p) { return p.hover == control.id(); });
}

Control *Router::holder(std::uint64_t pointer, PointerButton button) const noexcept {
    if (const Pointer *p = find(pointer))
        for (const Press &x : p->presses)
            if (x.button == button) return live(x.holder);
    return nullptr;
}

bool Router::is_held(const Control &control) const noexcept {
    for (const Pointer &p : pointers_)
        for (const Press &x : p.presses)
            if (x.holder == control.id()) return true;
    return false;
}

// ---- giving events ----

ControlEvent Router::event_of(const Pointer &p, ControlEventKind kind, PointerButton button) {
    ControlEvent e;
    e.kind = kind;
    e.window = p.window;
    e.pointer = p.id;
    e.pointer_kind = p.kind;
    e.button = button;
    e.pressure = p.pressure;
    e.mods = p.mods;
    e.time = p.time;
    return e;
}

bool Router::send(Control &c, ControlEvent e, Phase phase, basic::Vec2 at) {
    if (!c.delegate() || (c.disabled() && !closes(e.kind))) return false;
    e.phase = phase;
    e.pos = c.from_window(as<Vec2>(at));
    return c.delegate()->event(c, e);
}

bool Router::dispatch(Control &target, const ControlEvent &e, basic::Vec2 at) {
    Vector<ControlId> path;   // from the target up
    for (const Control *c = &target; c; c = c->parent()) path.push_back(c->id());
    for (std::size_t i = path.size(); i-- > 1;)
        if (Control *c = tree_.get(path[i]); c && send(*c, e, Phase::capture, at)) return true;
    for (std::size_t i = 0; i < path.size(); ++i)
        if (Control *c = tree_.get(path[i]); c && send(*c, e, i == 0 ? Phase::target : Phase::bubble, at)) return true;
    return false;
}

// ---- presses ----

/* Makes `to` (or no control) hold a button that is down; its holder gets cancel. */
void Router::give(std::uint64_t pointer, PointerButton button, ControlId to) {
    Pointer *p = find(pointer);
    Press *x = p ? find(*p, button) : nullptr;
    if (!x || x->holder == to) return;
    const ControlId old = x->holder;
    x->holder = to;
    x->no_click = true;
    const ControlEvent e = event_of(*p, ControlEventKind::cancel, button);
    if (Control *c = tree_.get(old)) send(*c, e, Phase::target, p->pos);
}

/* Forgets a press whose release will not come; its holder gets cancel. */
void Router::drop_press(std::uint64_t pointer, PointerButton button) {
    Pointer *p = find(pointer);
    Press *x = p ? find(*p, button) : nullptr;
    if (!x) return;
    const ControlId old = x->holder;
    p->presses.erase(p->presses.begin() + (x - p->presses.data()));
    const ControlEvent e = event_of(*p, ControlEventKind::cancel, button);
    if (Control *c = tree_.get(old)) send(*c, e, Phase::target, p->pos);
}

/* The control to tell of a held button; one that was hidden or disabled loses it. */
Control *Router::usable_holder(std::uint64_t pointer, PointerButton button) {
    Control *c = holder(pointer, button);
    if (!c || (!c->disabled() && c->shown())) return c;
    give(pointer, button, {});
    return nullptr;
}

void Router::drop_presses(WindowId window) {
    Vector<std::pair<std::uint64_t, PointerButton>> gone;
    for (const Pointer &p : pointers_)
        for (const Press &x : p.presses)
            if (x.window == window) gone.push_back({p.id, x.button});
    for (auto [pointer, button] : gone) drop_press(pointer, button);
}

bool Router::capture(Control &control, std::uint64_t pointer) {
    if (!shows(control)) return false;
    const ControlId id = control.id();
    bool any = false;
    for (PointerButton b : buttons) {
        Pointer *p = find(pointer);
        if (!p || !find(*p, b)) continue;
        any = true;
        give(pointer, b, id);
    }
    return any;
}

void Router::release(const Control &control, std::uint64_t pointer) {
    if (Pointer *p = find(pointer)) {
        for (Press &x : p->presses) {
            if (!(x.holder == control.id())) continue;
            x.holder = {};
            x.no_click = true;
        }
    }
}

// ---- hover ----

/* Looks at what is under the pointer now: exit to the old control, enter to the new. */
void Router::hover(std::uint64_t pointer) {
    Pointer *p = find(pointer);
    if (!p) return;
    const Control *found = p->over ? hit_test(p->window, as<Vec2>(p->pos)) : nullptr;
    const ControlId now = found ? found->id() : ControlId{}, old = p->hover;
    if (now == old) return;
    p->hover = now;
    const basic::Vec2 at = p->pos;
    ControlEvent e = event_of(*p, ControlEventKind::exit);
    if (Control *c = live(old)) send(*c, e, Phase::target, at);
    // (The exit's handler may have hidden the new control's root.)
    p = find(pointer);
    if (!p || !(p->hover == now)) return;
    e.kind = ControlEventKind::enter;
    if (Control *c = live(now)) send(*c, e, Phase::target, at);
}

void Router::leave(std::uint64_t pointer) {
    if (Pointer *p = find(pointer)) p->over = false;
    hover(pointer);
}

/* The pointer is gone (a finger lifted, a pen out of range). */
void Router::end(std::uint64_t pointer) {
    for (PointerButton b : buttons) drop_press(pointer, b);
    leave(pointer);
    std::erase_if(pointers_, [&](const Pointer &p) { return p.id == pointer; });
}

// ---- events ----

bool Router::has_press(const Event &e) const noexcept {
    const Pointer *p = find(e.pointer);
    return p && !p->presses.empty();
}

/* Notes where the pointer is; then drags, then what it hovers. */
void Router::moved(const Event &e) {
    layout(e.window);
    Pointer *p = find(e.pointer);
    if (!p) {
        pointers_.push_back({});
        p = &pointers_.back();
        p->id = e.pointer;
        p->window = e.window;
        p->pos = e.pos;
    } else if (p->window != e.window) {
        leave(e.pointer);   // (its exit is of the window it was in)
        p = find(e.pointer);
        if (!p) return;
    }
    const bool dragged = !p->presses.empty() && (p->window != e.window || !equal(p->pos, e.pos));
    p->kind = e.kind;
    p->window = e.window;
    p->pos = e.pos;
    p->over = true;
    p->pressure = e.pressure;
    p->mods = e.mods;
    p->time = e.time;
    if (dragged) {
        for (PointerButton b : buttons) {
            p = find(e.pointer);
            const Press *x = p ? find(*p, b) : nullptr;
            // (In another window the position means nothing to the holder.)
            if (!x || x->window != e.window) continue;
            const ControlEvent drag = event_of(*p, ControlEventKind::drag, b);
            if (Control *c = usable_holder(e.pointer, b)) dispatch(*c, drag, e.pos);
        }
        layout(e.window);
    }
    hover(e.pointer);
}

bool Router::pressed(const Event &e) {
    moved(e);
    drop_press(e.pointer, e.button);   // its release was lost
    layout(e.window);
    Pointer *p = find(e.pointer);
    if (!p) return false;
    Control *target = hit_test(e.window, as<Vec2>(e.pos));
    if (!target && !modal(e.window)) return false;
    p->presses.push_back({e.button, e.window, target ? target->id() : ControlId{}, target == nullptr});
    if (target) dispatch(*target, event_of(*p, ControlEventKind::down, e.button), e.pos);
    return true;
}

bool Router::released(const Event &e) {
    if (!find(e.pointer)) return false;
    moved(e);
    Control *c = usable_holder(e.pointer, e.button);
    Pointer *p = find(e.pointer);
    const Press *x = p ? find(*p, e.button) : nullptr;
    const bool ours = x != nullptr;
    if (x) {
        const Press press = *x;
        p->presses.erase(p->presses.begin() + (x - p->presses.data()));
        ControlEvent up = event_of(*p, ControlEventKind::up, e.button);
        if (c) dispatch(*c, up, e.pos);
        layout(e.window);
        if (c && !press.no_click && press.window == e.window) {
            Control *under = hit_test(e.window, as<Vec2>(e.pos));
            if (under && under->id() == press.holder) {
                up.kind = ControlEventKind::click;
                dispatch(*under, up, e.pos);
            }
        }
    }
    if (e.kind == PointerKind::touch) end(e.pointer);
    return ours;
}

bool Router::wheeled(const Event &e) {
    layout(e.window);
    Control *target = hit_test(e.window, as<Vec2>(e.pos));
    if (!target) return modal(e.window) != nullptr;
    ControlEvent w;
    w.kind = ControlEventKind::wheel;
    w.window = e.window;
    w.pointer = e.pointer;
    w.pointer_kind = e.kind;
    w.delta = as<Vec2>(e.delta);
    w.precise = e.precise;
    w.mods = e.mods;
    w.time = e.time;
    dispatch(*target, w, e.pos);
    return true;
}

bool Router::handle(const Event &e) {
    if (busy_) return false;
    const Busy busy(busy_);
    switch (e.type) {
    case EventType::pointer_enter:
    case EventType::pointer_move: {
        const bool ours = has_press(e);
        moved(e);
        return ours;
    }
    case EventType::pointer_down: return pressed(e);
    case EventType::pointer_up: return released(e);
    case EventType::pointer_cancel: {
        const bool ours = has_press(e);
        if (e.kind != PointerKind::mouse) end(e.pointer);
        else for (PointerButton b : buttons) drop_press(e.pointer, b);
        return ours;
    }
    case EventType::pointer_leave: {
        if (e.kind != PointerKind::mouse) end(e.pointer);
        // (The leave of one window may come after the enter of the next.)
        else if (const Pointer *p = find(e.pointer); p && p->window == e.window) leave(e.pointer);
        return false;
    }
    case EventType::wheel: return wheeled(e);
    case EventType::window_blur: drop_presses(e.window); return false;   // no release will come
    case EventType::window_resize: set_window_size(e.window, as<Vec2>(e.size)); return false;
    default: return false;
    }
}

void Router::update() {
    if (busy_) return;
    const Busy busy(busy_);
    Vector<WindowId> windows;
    for (const Root &r : roots_)
        if (std::find(windows.begin(), windows.end(), r.window) == windows.end()) windows.push_back(r.window);
    for (WindowId w : windows) layout(w);
    Vector<std::uint64_t> ids;
    for (const Pointer &p : pointers_) ids.push_back(p.id);
    for (std::uint64_t id : ids) {
        for (PointerButton b : buttons) usable_holder(id, b);
        hover(id);
    }
}

}  // namespace finlet
