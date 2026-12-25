#include "finlet/router.hpp"

#include <algorithm>
#include <cmath>

namespace finlet {

namespace {

/* What ends something a control was already told of: it hears it even when it was
   disabled since. */
bool closes(ControlEventKind k) noexcept {
    return k == ControlEventKind::exit || k == ControlEventKind::cancel || k == ControlEventKind::drag_leave ||
           k == ControlEventKind::drag_end || k == ControlEventKind::blur || k == ControlEventKind::files_leave;
}

/* Focus and key events come from no pointer. */
bool has_pos(ControlEventKind k) noexcept {
    return k < ControlEventKind::focus || k >= ControlEventKind::files_over;
}

bool is_modifier(Key k) noexcept { return k >= Key::left_ctrl && k <= Key::right_super; }

const ControlId *window_focus(const auto &focuses, WindowId window) noexcept {
    for (const auto &f : focuses)
        if (f.window == window) return &f.control;
    return nullptr;
}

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
    set_focus(window, {});
    std::erase_if(keys_, [&](const HeldKey &k) { return k.window == window; });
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

std::optional<WindowId> Router::window_of(Control &control) const noexcept {
    if (&control.tree() != &tree_) return std::nullopt;
    const ControlId top = control.root().id();
    for (const Root &r : roots_)
        if (r.id == top) return r.window;
    return std::nullopt;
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

std::optional<Vec2> Router::position(WindowId window, std::uint64_t pointer) const noexcept {
    const Pointer *p = find(pointer);
    return p && p->over && p->window == window ? std::optional<Vec2>(as<Vec2>(p->pos)) : std::nullopt;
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

// ---- the states that styles select ----

/* Brings a control's states up to date; before any handler hears of the change. */
void Router::note_states(ControlId id) {
    Control *c = tree_.get(id);
    if (!c) return;
    StateMask now = state::none;
    if (is_hovered(*c)) now |= state::hover;
    if (is_held(*c)) now |= state::held;
    if (is_focused(*c)) now |= by_keys_ ? state::focus | state::focus_visible : state::focus;
    c->assign_states(state::hover | state::held | state::focus | state::focus_visible, now);
}

/* The last input was a key, or a press. */
void Router::note_input(bool by_keys) {
    if (by_keys_ == by_keys) return;
    by_keys_ = by_keys;
    for (const Focus &f : focuses_) note_states(f.control);
}

Router::~Router() {
    Vector<ControlId> ids;
    for (const Focus &f : focuses_) ids.push_back(f.control);
    for (const Pointer &p : pointers_) {
        ids.push_back(p.hover);
        for (const Press &x : p.presses) ids.push_back(x.holder);
    }
    focuses_.clear();
    pointers_.clear();
    for (ControlId id : ids) note_states(id);
}

// ---- giving events ----

ControlEvent Router::event_of(const Pointer &p, ControlEventKind kind, const Press *press) {
    ControlEvent e;
    e.kind = kind;
    e.window = p.window;
    e.pointer = p.id;
    e.pointer_kind = p.kind;
    e.start = as<Vec2>(press ? press->start : p.pos);
    if (press) {
        e.button = press->button;
        e.clicks = press->clicks;
    }
    e.pressure = p.pressure;
    e.mods = p.mods;
    e.time = p.time;
    return e;
}

ControlEvent Router::event_of(const Pointer &p, ControlEventKind kind, const Drag &drag) {
    ControlEvent e = event_of(p, kind);
    for (const Press &x : p.presses)
        if (x.button == drag.button) e = event_of(p, kind, &x);
    e.button = drag.button;
    e.payload = drag.payload;
    e.source = drag.source;
    return e;
}

bool Router::send(Control &c, ControlEvent e, Phase phase, basic::Vec2 at) {
    if (!c.delegate() || (c.disabled() && !closes(e.kind))) return false;
    e.phase = phase;
    if (phase == Phase::target) e.target = c.id();
    if (has_pos(e.kind)) {
        e.pos = c.from_window(as<Vec2>(at));
        e.start = c.from_window(e.start);
    }
    return c.delegate()->event(c, e);
}

ControlId Router::dispatch(Control &target, ControlEvent e, basic::Vec2 at, bool bubble) {
    e.target = target.id();
    Vector<ControlId> path;   // from the target up
    for (const Control *c = &target; c; c = c->parent()) path.push_back(c->id());
    for (std::size_t i = path.size(); i-- > 1;)
        if (Control *c = tree_.get(path[i]); c && send(*c, e, Phase::capture, at)) return path[i];
    for (std::size_t i = 0; i < (bubble ? path.size() : 1); ++i)
        if (Control *c = tree_.get(path[i]); c && send(*c, e, i == 0 ? Phase::target : Phase::bubble, at))
            return path[i];
    return {};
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
    note_states(old);
    note_states(to);
    const ControlEvent e = event_of(*p, ControlEventKind::cancel, x);
    if (Control *c = tree_.get(old)) send(*c, e, Phase::target, p->pos);
}

/* Forgets a press whose release will not come; its holder gets cancel. */
void Router::drop_press(std::uint64_t pointer, PointerButton button) {
    Pointer *p = find(pointer);
    Press *x = p ? find(*p, button) : nullptr;
    if (!x) return;
    const ControlId old = x->holder;
    const ControlEvent e = event_of(*p, ControlEventKind::cancel, x);
    const basic::Vec2 at = p->pos;
    p->presses.erase(p->presses.begin() + (x - p->presses.data()));
    note_states(old);
    if (p->drag && p->drag->button == button) end_drag(pointer, false);
    if (Control *c = tree_.get(old)) send(*c, e, Phase::target, at);
}

/* The control to tell of a held button; one that was hidden, disabled or taken out of its
   window loses it. */
Control *Router::usable_holder(std::uint64_t pointer, PointerButton button) {
    Pointer *p = find(pointer);
    const Press *x = p ? find(*p, button) : nullptr;
    Control *c = x ? tree_.get(x->holder) : nullptr;
    if (!c || (shows(*c) && !c->disabled() && c->shown())) return c;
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
    note_states(control.id());
}

// ---- gestures ----

/* How many presses in a row this is: quick, near each other, on one control. */
std::uint32_t Router::count_click(const Event &e, ControlId target) {
    const float slop = e.kind == PointerKind::touch ? gestures_.touch_click_distance : gestures_.click_distance;
    const Click &l = last_click_;
    const bool again = l.count > 0 && l.control == target && l.window == e.window && l.kind == e.kind &&
                       l.button == e.button && e.time - l.time <= gestures_.click_time &&
                       std::fabs(e.pos.x - l.pos.x) <= slop && std::fabs(e.pos.y - l.pos.y) <= slop;
    last_click_ = {target, e.window, e.kind, e.button, e.pos, e.time, again ? l.count + 1 : 1};
    return last_click_.count;
}

/* Gives a drag_start or a long_press, in which start_drag may name an ancestor. */
ControlId Router::gesture(std::uint64_t pointer, PointerButton button, Control &target, const ControlEvent &e,
                          basic::Vec2 at) {
    gesture_ = {pointer, button, target.id()};
    const ControlId handler = dispatch(target, e, at);
    gesture_ = {};
    return handler;
}

/* The pointer moved with this button held: drag_start once it is far enough, then drag. */
void Router::drag_press(std::uint64_t pointer, PointerButton button) {
    Control *c = usable_holder(pointer, button);
    if (!c) return;
    Pointer *p = find(pointer);
    Press *x = p ? find(*p, button) : nullptr;
    if (!x) return;
    const basic::Vec2 at = p->pos;
    const float far = p->kind == PointerKind::touch ? gestures_.touch_drag_distance : gestures_.drag_distance;
    if (!x->started && std::hypot(at.x - x->start.x, at.y - x->start.y) >= far) {
        x->started = true;
        const ControlId held = c->id();
        const ControlId handler = gesture(pointer, button, *c, event_of(*p, ControlEventKind::drag_start, x), at);
        p = find(pointer);
        x = p ? find(*p, button) : nullptr;
        if (!x) return;
        // An ancestor takes the drag, unless a handler gave the button to another already.
        if (!handler.none() && !(handler == held) && x->holder == held && live(handler)) give(pointer, button, handler);
        c = usable_holder(pointer, button);
        p = find(pointer);
        x = p ? find(*p, button) : nullptr;
        if (!c || !x) return;
    }
    dispatch(*c, event_of(*p, ControlEventKind::drag, x), at);
}

/* A frame passed with this button held: long_press for a finger that rested. */
void Router::rest_press(std::uint64_t pointer, PointerButton button, double time) {
    Control *c = usable_holder(pointer, button);
    Pointer *p = find(pointer);
    Press *x = p ? find(*p, button) : nullptr;
    if (!c || !x || p->kind != PointerKind::touch || x->started || x->rested ||
        !(time - x->time >= gestures_.long_press_time))
        return;
    x->rested = true;
    ControlEvent e = event_of(*p, ControlEventKind::long_press, x);
    e.time = time;
    if (gesture(pointer, button, *c, e, x->start).none()) return;
    p = find(pointer);
    x = p ? find(*p, button) : nullptr;
    if (x) x->no_click = true;
}

std::optional<double> Router::next_update() const noexcept {
    std::optional<double> at;
    for (const Pointer &p : pointers_) {
        if (p.kind != PointerKind::touch) continue;
        for (const Press &x : p.presses) {
            if (x.started || x.rested || !live(x.holder)) continue;
            const double due = x.time + gestures_.long_press_time;
            if (!at || due < *at) at = due;
        }
    }
    return at;
}

// ---- drag and drop ----

bool Router::start_drag(Control &source, std::uint64_t payload, std::uint64_t pointer) {
    Pointer *p = find(pointer);
    if (!p || p->drag || !shows(source) || source.disabled() || !source.shown()) return false;
    const ControlId id = source.id();
    PointerButton button = PointerButton::none;
    bool any = false;
    if (!gesture_.target.none() && gesture_.pointer == pointer) {
        const Control *t = tree_.get(gesture_.target);
        const Press *x = find(*p, gesture_.button);
        if (x && !(x->holder == id) && x->holder == gesture_.target && t && t->inside(source))
            give(pointer, gesture_.button, id);
        p = find(pointer);
        x = p ? find(*p, gesture_.button) : nullptr;
        any = x && x->holder == id;
        button = gesture_.button;
    }
    if (!p || p->drag || !tree_.get(id)) return false;   // (the cancel's handler may do anything)
    for (const Press &x : p->presses) {
        if (any) break;
        any = x.holder == id;
        button = x.button;
    }
    if (!any) return false;
    Press *x = find(*p, button);
    x->started = true;    // nobody may take the drag any more
    x->no_click = true;
    Drag d;
    d.serial = ++last_drag_;
    d.source = id;
    d.payload = payload;
    d.button = button;
    p->drag = std::move(d);
    return true;
}

bool Router::cancel_drag(std::uint64_t pointer) {
    const Pointer *p = find(pointer);
    if (!p || !p->drag) return false;
    end_drag(pointer, false);
    return true;
}

Vector<CarriedDrag> Router::drags() const {
    Vector<CarriedDrag> out;
    for (const Pointer &p : pointers_)
        if (p.drag) out.push_back({p.id, p.drag->source, p.drag->payload, p.window, as<Vec2>(p.pos), p.drag->target});
    return out;
}

bool Router::dragging(const Control &control) const noexcept {
    return std::any_of(pointers_.begin(), pointers_.end(),
                       [&](const Pointer &p) { return p.drag && p.drag->source == control.id(); });
}

Router::Drag *Router::find_drag(std::uint64_t pointer, std::uint64_t serial) noexcept {
    Pointer *p = find(pointer);
    return p && p->drag && p->drag->serial == serial ? &*p->drag : nullptr;
}

/* Tells the controls under the pointer of what it carries, and asks which accepts it. */
void Router::drag_over(std::uint64_t pointer) {
    Pointer *p = find(pointer);
    if (!p || !p->drag) return;
    if (!live(p->drag->source)) return end_drag(pointer, false);
    const std::uint64_t serial = p->drag->serial;
    layout(p->window);
    p = find(pointer);
    Drag *d = find_drag(pointer, serial);
    if (!d) return;
    Control *under = p->over ? hit_test(p->window, as<Vec2>(p->pos)) : nullptr;
    Vector<ControlId> path;   // from the root down
    for (const Control *c = under; c; c = c->parent())
        if (c->delegate() && !c->disabled()) path.insert(path.begin(), c->id());
    d->fresh = false;
    d->under = under ? under->id() : ControlId{};
    const ControlId asked = d->under;
    const basic::Vec2 at = p->pos;
    ControlEvent e = event_of(*p, ControlEventKind::drag_leave, *d);
    const auto has = [](const Vector<ControlId> &v, ControlId id) {
        return std::find(v.begin(), v.end(), id) != v.end();
    };

    // `over` always holds the controls that got an enter and no leave: a handler may end the drag.
    const Vector<ControlId> old = d->over;
    for (std::size_t i = old.size(); i-- > 0;) {
        if (has(path, old[i])) continue;
        std::erase(d->over, old[i]);
        if (Control *c = tree_.get(old[i])) send(*c, e, Phase::target, at);
        if (!(d = find_drag(pointer, serial))) return;
    }
    e.kind = ControlEventKind::drag_enter;
    for (ControlId id : path) {
        Control *c = tree_.get(id);
        if (!c || c->disabled() || has(old, id)) continue;
        d->over.push_back(id);
        send(*c, e, Phase::target, at);
        if (!(d = find_drag(pointer, serial))) return;
    }
    e.kind = ControlEventKind::drag_over;
    Control *c = tree_.get(asked);
    const ControlId target = c ? dispatch(*c, e, at) : ControlId{};
    if ((d = find_drag(pointer, serial))) d->target = target;
}

void Router::end_drag(std::uint64_t pointer, bool drop) {
    if (drop) drag_over(pointer);
    Pointer *p = find(pointer);
    if (!p || !p->drag) return;
    const Drag d = std::move(*p->drag);
    p->drag.reset();
    const basic::Vec2 at = p->pos;
    ControlEvent e = event_of(*p, ControlEventKind::drop, d);
    if (Control *c = drop ? live(d.target) : nullptr; c && c->shown()) e.accepted = send(*c, e, Phase::target, at);
    const bool accepted = std::exchange(e.accepted, false);
    e.kind = ControlEventKind::drag_leave;
    for (std::size_t i = d.over.size(); i-- > 0;)
        if (Control *c = tree_.get(d.over[i])) send(*c, e, Phase::target, at);
    e.kind = ControlEventKind::drag_end;
    e.accepted = accepted;
    if (Control *c = tree_.get(d.source)) send(*c, e, Phase::target, at);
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
    note_states(old);
    note_states(now);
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

// ---- the focus ----

Control *Router::focused(WindowId window) const noexcept {
    const ControlId *id = window_focus(focuses_, window);
    return id ? live(*id) : nullptr;
}

bool Router::is_focused(const Control &control) const noexcept {
    return std::any_of(focuses_.begin(), focuses_.end(), [&](const Focus &f) { return f.control == control.id(); });
}

bool Router::may_focus(const Control &c, WindowId window) const noexcept {
    if (!c.focusable() || c.disabled() || !c.shown()) return false;
    const Control *top = &c;
    while (top->parent()) top = top->parent();
    const auto here = [&](const Root &r) { return r.id == top->id() && r.window == window; };
    if (std::none_of(roots_.begin(), roots_.end(), here)) return false;
    const Control *m = modal(window);
    return !m || m == top;
}

/* Moves a window's focus, with a blur for each focus: none has it while the old one
   gets its blur, whose handler may give it to another. */
void Router::set_focus(WindowId window, ControlId to) {
    const auto slot = [&]() -> Focus * {
        for (Focus &f : focuses_)
            if (f.window == window) return &f;
        return nullptr;
    };
    if (Focus *f = slot()) {
        const ControlId old = f->control;
        if (old == to) return;
        focuses_.erase(focuses_.begin() + (f - focuses_.data()));
        note_states(old);
        ControlEvent e;
        e.kind = ControlEventKind::blur;
        e.window = window;
        if (Control *c = tree_.get(old)) send(*c, e, Phase::target, {});
        if (slot()) return;
    }
    if (to.none()) return;
    layout(window);   // (to know where it is: it may be new)
    Control *c = tree_.get(to);
    if (!c || !may_focus(*c, window) || slot()) return;
    focuses_.push_back({window, to});
    note_states(to);
    for (Control *p = c->parent(); p; p = p->parent())
        if (p->kind() == LayoutKind::scroll) p->reveal(*c);
    ControlEvent e;
    e.kind = ControlEventKind::focus;
    e.window = window;
    send(*c, e, Phase::target, {});
}

bool Router::focus(Control &control) {
    if (&control.tree() != &tree_) return false;
    const ControlId top = control.root().id(), id = control.id();
    for (const Root &r : roots_) {
        if (!(r.id == top)) continue;
        const WindowId window = r.window;
        if (!may_focus(control, window)) return false;
        set_focus(window, id);
        const ControlId *now = window_focus(focuses_, window);
        return now && *now == id;
    }
    return false;
}

void Router::clear_focus(WindowId window) { set_focus(window, {}); }

/* The window's focused control; one that can no longer have the focus loses it. */
Control *Router::usable_focus(WindowId window) {
    const ControlId *id = window_focus(focuses_, window);
    if (!id) return nullptr;
    if (Control *c = tree_.get(*id); c && may_focus(*c, window)) return c;
    set_focus(window, {});
    return nullptr;
}

/* The controls that can take the focus now, in tree order. */
Vector<ControlId> Router::focus_order(WindowId window) const {
    Vector<Control *> next;   // a stack
    if (Control *m = modal(window)) next.push_back(m);
    else next = roots(window);
    std::reverse(next.begin(), next.end());
    Vector<ControlId> out;
    while (!next.empty()) {
        const Control *c = next.back();
        next.pop_back();
        if (!c->visible()) continue;
        if (c->focusable() && !c->disabled()) out.push_back(c->id());
        next.insert(next.end(), c->children().rbegin(), c->children().rend());
    }
    return out;
}

bool Router::focus_next(WindowId window, bool back) {
    note_input(true);
    const Control *from = usable_focus(window);
    const Vector<ControlId> order = focus_order(window);
    if (order.empty()) return false;
    const std::size_t n = order.size();
    std::size_t to = back ? n - 1 : 0;
    if (from) {
        const auto at = std::find(order.begin(), order.end(), from->id());
        if (at != order.end()) to = (static_cast<std::size_t>(at - order.begin()) + (back ? n - 1 : 1)) % n;
    }
    set_focus(window, order[to]);
    return true;
}

/* To the neighbour the control names, or to the control whose middle is nearest that
   way: the distance along the arrow plus twice the distance across it. */
bool Router::move_focus(WindowId window, Arrow arrow) {
    note_input(true);
    layout(window);
    const Control *from = usable_focus(window);
    if (!from) return false;
    if (const Control *named = tree_.get(from->neighbor(arrow))) {
        if (!may_focus(*named, window)) return false;
        set_focus(window, named->id());
        return true;
    }
    const auto middle = [](const Control &c) {
        const basic::Rect r = as<basic::Rect>(c.window_rect());
        return basic::Vec2{r.x + r.w / 2.0f, r.y + r.h / 2.0f};
    };
    const basic::Vec2 start = middle(*from);
    ControlId best;
    float best_score = unlimited;
    for (ControlId id : focus_order(window)) {
        if (id == from->id()) continue;
        const basic::Vec2 m = middle(*tree_.get(id));
        const float dx = m.x - start.x, dy = m.y - start.y;
        const bool sideways = arrow == Arrow::left || arrow == Arrow::right;
        const bool less = arrow == Arrow::left || arrow == Arrow::up;
        const float along = (sideways ? dx : dy) * (less ? -1.0f : 1.0f);
        if (!(along > 0.5f)) continue;
        const float score = along + 2.0f * std::fabs(sideways ? dy : dx);
        if (score < best_score) {
            best = id;
            best_score = score;
        }
    }
    if (best.none()) return false;
    set_focus(window, best);
    return true;
}

bool Router::give_focused(WindowId window, ControlEvent e, bool bubble) {
    Control *c = usable_focus(window);
    e.window = window;
    return c && !dispatch(*c, e, {}, bubble).none();
}

bool Router::confirm(WindowId window) {
    note_input(true);
    ControlEvent e;
    e.kind = ControlEventKind::confirm;
    return give_focused(window, e, false);   // (a button inside a button: the inner one's alone)
}

bool Router::dismiss(WindowId window) {
    note_input(true);
    ControlEvent e;
    e.kind = ControlEventKind::dismiss;
    return give_focused(window, e);
}

// ---- keys ----

bool Router::key_down(const Event &e) {
    if (!is_modifier(e.key)) note_input(true);
    const auto held = [&](const HeldKey &k) { return k.key == e.key; };
    const bool ours = std::any_of(keys_.begin(), keys_.end(), held);
    const bool repeat = e.repeat || ours;
    // (The repeats of a key that the program saw pressed stay out of keys_: its release is the program's.)
    const auto take = [&] {
        if (!repeat) keys_.push_back({e.window, e.key});
        return true;
    };

    if (e.key == Key::escape) {
        Vector<std::uint64_t> carrying;
        for (const Pointer &p : pointers_)
            if (p.drag && p.window == e.window) carrying.push_back(p.id);
        if (!carrying.empty()) {
            take();
            if (!repeat)
                for (std::uint64_t id : carrying) cancel_drag(id);
            return true;
        }
    }

    ControlEvent k;
    k.kind = ControlEventKind::key;
    k.key = e.key;
    k.codepoint = e.codepoint;
    k.repeat = repeat;
    k.mods = e.mods;
    k.time = e.time;
    if (give_focused(e.window, k)) return take();
    if (shortcuts_.run(tree_, usable_focus(e.window), e)) return take();
    if (e.mods & (mod_ctrl | mod_alt | mod_super)) return ours;
    bool taken = false;
    switch (e.key) {
    case Key::tab: taken = focus_next(e.window, (e.mods & mod_shift) != 0); break;
    case Key::left: taken = move_focus(e.window, Arrow::left); break;
    case Key::right: taken = move_focus(e.window, Arrow::right); break;
    case Key::up: taken = move_focus(e.window, Arrow::up); break;
    case Key::down: taken = move_focus(e.window, Arrow::down); break;
    case Key::enter:
    case Key::kp_enter:
    case Key::space: taken = !repeat && confirm(e.window); break;
    case Key::escape: taken = !repeat && dismiss(e.window); break;
    default: break;
    }
    return taken ? take() : ours;
}

bool Router::key_up(const Event &e) {
    if (std::erase_if(keys_, [&](const HeldKey &k) { return k.key == e.key; }) == 0) return false;
    ControlEvent k;
    k.kind = ControlEventKind::key_up;
    k.key = e.key;
    k.codepoint = e.codepoint;
    k.mods = e.mods;
    k.time = e.time;
    give_focused(e.window, k);
    return true;
}

bool Router::typed(const Event &e) {
    ControlEvent t;
    t.kind = e.type == EventType::text ? ControlEventKind::text : ControlEventKind::composition;
    t.text = e.text;
    t.cursor = e.cursor;
    t.selection_length = e.selection_length;
    t.mods = e.mods;
    t.time = e.time;
    return give_focused(e.window, t);
}

// ---- events ----

bool Router::has_press(const Event &e) const noexcept {
    const Pointer *p = find(e.pointer);
    return p && !p->presses.empty();
}

/* Notes where the pointer is; then drags, what it hovers, and what it carries. */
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
            drag_press(e.pointer, b);
        }
        layout(e.window);
    }
    hover(e.pointer);
    p = find(e.pointer);
    if (p && p->drag && (dragged || p->drag->fresh)) drag_over(e.pointer);
}

bool Router::pressed(const Event &e) {
    moved(e);
    drop_press(e.pointer, e.button);   // its release was lost
    layout(e.window);
    Pointer *p = find(e.pointer);
    if (!p) return false;
    Control *target = hit_test(e.window, as<Vec2>(e.pos));
    if (!target && !modal(e.window)) return false;
    Press x;
    x.button = e.button;
    x.window = e.window;
    x.start = e.pos;
    x.time = e.time;
    x.no_click = target == nullptr;
    if (target) {
        x.holder = target->id();
        x.clicks = count_click(e, x.holder);
    }
    p->presses.push_back(x);
    note_states(x.holder);
    note_input(false);
    if (!target) return true;
    const ControlEvent down = event_of(*p, ControlEventKind::down, &x);
    for (const Control *c = target; c && !c->disabled(); c = c->parent()) {
        if (!may_focus(*c, e.window)) continue;
        set_focus(e.window, c->id());
        break;
    }
    // (The blur's and the focus's handlers may have taken the press, or the control.)
    target = holder(e.pointer, e.button);
    if (target && target->id() == x.holder) dispatch(*target, down, e.pos);
    return true;
}

bool Router::released(const Event &e) {
    if (!find(e.pointer)) return false;
    moved(e);
    usable_holder(e.pointer, e.button);
    Pointer *p = find(e.pointer);
    const Press *x = p ? find(*p, e.button) : nullptr;
    const bool ours = x != nullptr;
    if (x) {
        const Press press = *x;
        ControlEvent up = event_of(*p, ControlEventKind::up, x);
        p->presses.erase(p->presses.begin() + (x - p->presses.data()));
        note_states(press.holder);
        if (p->drag && p->drag->button == e.button) end_drag(e.pointer, true);
        Control *c = live(press.holder);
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
    w.start = as<Vec2>(e.pos);
    w.delta = as<Vec2>(e.delta);
    w.precise = e.precise;
    w.mods = e.mods;
    w.time = e.time;
    dispatch(*target, w, e.pos);
    return true;
}

/* Files over a window: asks who takes them, and tells the one that did before. */
bool Router::files(const Event &e) {
    ControlEvent o;
    o.kind = ControlEventKind::files_over;
    o.window = e.window;
    o.start = as<Vec2>(e.pos);
    o.mods = e.mods;
    o.time = e.time;
    ControlId target;
    if (e.type != EventType::files_leave) {
        layout(e.window);
        ControlId asked;
        if (Control *under = hit_test(e.window, as<Vec2>(e.pos))) {
            const Control *top = under;
            while (top->parent()) top = top->parent();
            asked = top->id();
            target = dispatch(*under, o, e.pos);
        }
        // Where nothing is, or nobody wants them, a root may take them for the whole window.
        Vector<ControlId> rest;
        for (const Control *r : roots(e.window)) rest.insert(rest.begin(), r->id());
        if (const Control *m = modal(e.window)) rest = {m->id()};
        for (ControlId id : rest)
            if (Control *r = target.none() && !(id == asked) ? live(id) : nullptr; r && send(*r, o, Phase::target, e.pos))
                target = id;
    }
    const auto leave = [&](ControlId id) {
        o.kind = ControlEventKind::files_leave;
        o.text = {};
        if (Control *c = tree_.get(id)) send(*c, o, Phase::target, e.pos);
    };
    if (const ControlId old = std::exchange(files_, target); !(old == target)) leave(old);
    if (e.type != EventType::files_drop) return !target.none();
    files_ = {};
    o.kind = ControlEventKind::files_drop;
    o.text = e.text;
    Control *c = live(target);
    const bool taken = c && send(*c, o, Phase::target, e.pos);
    leave(target);
    return taken;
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
    case EventType::key_down: return key_down(e);
    case EventType::key_up: return key_up(e);
    case EventType::text:
    case EventType::composition: return typed(e);
    case EventType::files_over:
    case EventType::files_leave:
    case EventType::files_drop: return files(e);
    case EventType::window_blur:   // no release will come
        drop_presses(e.window);
        last_click_ = {};
        std::erase_if(keys_, [&](const HeldKey &k) { return k.window == e.window; });
        return false;
    case EventType::window_resize: set_window_size(e.window, as<Vec2>(e.size)); return false;
    default: return false;
    }
}

void Router::update(double time) {
    if (busy_) return;
    const Busy busy(busy_);
    Vector<WindowId> windows;
    for (const Root &r : roots_)
        if (std::find(windows.begin(), windows.end(), r.window) == windows.end()) windows.push_back(r.window);
    for (WindowId w : windows) layout(w);
    windows.clear();
    for (const Focus &f : focuses_) windows.push_back(f.window);
    for (WindowId w : windows) usable_focus(w);
    Vector<std::uint64_t> ids;
    for (const Pointer &p : pointers_) ids.push_back(p.id);
    for (std::uint64_t id : ids) {
        for (PointerButton b : buttons) rest_press(id, b, time);
        if (const Pointer *p = find(id)) layout(p->window);
        hover(id);
        const Pointer *p = find(id);
        if (!p || !p->drag) continue;
        const Control *under = p->over ? hit_test(p->window, as<Vec2>(p->pos)) : nullptr;
        if (p->drag->fresh || !live(p->drag->source) || !((under ? under->id() : ControlId{}) == p->drag->under))
            drag_over(id);
    }
    // (What the pointers and the focus did may have styles that change a layout.)
    windows.clear();
    for (const Root &r : roots_)
        if (std::find(windows.begin(), windows.end(), r.window) == windows.end()) windows.push_back(r.window);
    for (WindowId w : windows) layout(w);
}

}  // namespace finlet
