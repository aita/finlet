/*
 * Pointer input for the control tree: which control is under a pointer, which
 * holds its buttons, and the events they get.
 *
 * A Router serves the windows of one Tree. The program tells it each window's
 * roots, gives it the platform's Events with `handle`, and calls `update` once a
 * frame. It runs the layout before it looks for a control, so it never sees a
 * stale one. Controls hear through ControlDelegate::event, while handle or update
 * runs.
 *
 * Every pointer (the mouse, each finger, a pen) hovers and presses on its own;
 * ControlEvent::pointer says which one an event is of. The control pressed holds
 * the button until its release, wherever the pointer goes; another control may
 * take it with `capture`. While a button is held the platform reports the pointer
 * in the window of the press.
 *
 * Phases, as in the DOM: down, up, click, drag and wheel first go down the tree,
 * from the root to the control they are for (Phase::capture), then to that control
 * (Phase::target), then back up (Phase::bubble). True from any of them stops the
 * event there. enter, exit and cancel go to their control alone.
 *
 * Handlers may do anything to the tree and to the router's roots, windows and
 * captures; they must not call `handle` or `update` (those then do nothing).
 */
#ifndef FINLET_ROUTER_HPP
#define FINLET_ROUTER_HPP

#include <cstdint>

#include "finlet/control.hpp"
#include "finlet/input.hpp"
#include "finlet/memory.hpp"
#include "finlet/types.hpp"

namespace finlet {

enum class ControlEventKind : std::uint8_t {
    enter,    // the pointer came over it (not over a control inside it)
    exit,     // the pointer left it: one for each enter, unless it left the tree or was destroyed
    down,     // a button was pressed over it; it holds the button now
    up,       // the button it holds was released, anywhere
    click,    // ... over it, after its up, unless the press was taken away
    drag,     // the pointer moved while it holds the button, from the first pixel
    cancel,   // the button was taken from it: no up or click will come; undo what the press began
    wheel,    // the wheel turned over it: delta
};

enum class Phase : std::uint8_t { capture, target, bubble };

struct ControlEvent {
    ControlEventKind kind = ControlEventKind::enter;
    Phase phase = Phase::target;
    Vec2 pos = vec2(0.0f, 0.0f);     // the pointer, in the space of the control that gets the event
    WindowId window = 0;
    std::uint64_t pointer = 0;       // as Event::pointer
    PointerKind pointer_kind = PointerKind::mouse;
    PointerButton button = PointerButton::none;   // down, up, click, drag, cancel
    Vec2 delta = vec2(0.0f, 0.0f);   // wheel: lines, as Event::delta (positive y scrolls up)
    bool precise = false;            // wheel
    float pressure = 0.0f;
    std::uint16_t mods = mod_none;
    double time = 0.0;               // Event::time; for an event `update` made, that of the pointer's last
};

class Router {
public:
    /* The tree must outlive the router. */
    explicit Router(Tree &tree) noexcept : tree_(tree) {}
    Router(const Router &) = delete;
    Router &operator=(const Router &) = delete;

    // ---- windows and their roots ----
    /* The window's size in logical pixels, which its roots are laid out for. A
       window_resize event sets it too. */
    void set_window_size(WindowId window, Vec2 size);
    Vec2 window_size(WindowId window) const noexcept;
    /* Shows a root in a window, over the roots of the same Control::z already there
       (also when it was shown before). False for a control of another tree, or one
       with a parent. A root that gets a parent or is destroyed is no longer shown. */
    bool add_root(Control &root, WindowId window = 0);
    /* False when it was not shown. */
    bool remove_root(const Control &root);
    /* The window is gone: its presses are cancelled, its roots no longer shown. */
    void forget_window(WindowId window);
    /* The window's roots, back to front: by Control::z, then the order added. */
    Vector<Control *> roots(WindowId window) const;
    /* The window's topmost visible modal root, or null: it alone takes the input. */
    Control *modal(WindowId window) const;
    /* Whether the control is in a root shown in some window. */
    bool shows(Control &control) const noexcept;

    /* Lays out the window's roots that need it. Whether one did. */
    bool layout(WindowId window);

    // ---- input ----
    /* Gives the UI one event. Whether the UI took it: a press or a wheel over a
       control (or anywhere, under a modal root), and the moves, release and cancel
       of a press it took. A program that has other uses for input (a game) leaves
       those events alone. */
    bool handle(const Event &event);
    /* Once a frame, before drawing: lays out every window, gives up presses whose
       control was hidden or disabled, and looks again at what is under each pointer
       (controls move under a pointer that rests). */
    void update();

    /* The topmost control at a point of the window, as of the last layout. */
    Control *hit_test(WindowId window, Vec2 p) const;

    // ---- pointers ----
    /* The control under the pointer, or null. */
    Control *hovered(std::uint64_t pointer = 0) const noexcept;
    bool is_hovered(const Control &control) const noexcept;
    /* The control that holds the pointer's button, or null. */
    Control *holder(std::uint64_t pointer, PointerButton button) const noexcept;
    /* Whether it holds any button of any pointer. */
    bool is_held(const Control &control) const noexcept;
    /* Makes a control hold every button of the pointer that is down and that the UI
       took: its drag and up come to it. A control that held one gets cancel. The
       press then makes no click. Whether there was such a button. */
    bool capture(Control &control, std::uint64_t pointer = 0);
    /* Lets go of the pointer's buttons that the control holds: their release is still
       the UI's, but no control hears of it. */
    void release(const Control &control, std::uint64_t pointer = 0);

private:
    struct Root {
        ControlId id;
        WindowId window = 0;
    };
    struct Size {
        WindowId window = 0;
        basic::Vec2 size;
    };
    /* A button that is down and that the UI took. */
    struct Press {
        PointerButton button = PointerButton::none;
        WindowId window = 0;
        ControlId holder;          // none: outside a modal root, or let go
        bool no_click = false;
    };
    struct Pointer {
        std::uint64_t id = 0;
        PointerKind kind = PointerKind::mouse;
        WindowId window = 0;
        basic::Vec2 pos;
        bool over = false;         // it is in the window: pos is where
        ControlId hover;
        float pressure = 0.0f;
        std::uint16_t mods = mod_none;
        double time = 0.0;
        Vector<Press> presses;
    };
    struct Busy;

    // A handler may change any of the vectors: nothing below keeps a pointer into
    // them, or to a Control, over a call of `send` or `dispatch`.
    Pointer *find(std::uint64_t pointer) noexcept;
    const Pointer *find(std::uint64_t pointer) const noexcept;
    static Press *find(Pointer &p, PointerButton button) noexcept;
    Control *live(ControlId id) const noexcept;
    static ControlEvent event_of(const Pointer &p, ControlEventKind kind, PointerButton button = PointerButton::none);

    static bool send(Control &c, ControlEvent e, Phase phase, basic::Vec2 at);
    bool dispatch(Control &target, const ControlEvent &e, basic::Vec2 at);

    void give(std::uint64_t pointer, PointerButton button, ControlId to);
    void drop_press(std::uint64_t pointer, PointerButton button);
    Control *usable_holder(std::uint64_t pointer, PointerButton button);
    void hover(std::uint64_t pointer);
    void leave(std::uint64_t pointer);
    void end(std::uint64_t pointer);

    void moved(const Event &e);
    bool pressed(const Event &e);
    bool released(const Event &e);
    bool wheeled(const Event &e);
    bool has_press(const Event &e) const noexcept;
    void drop_presses(WindowId window);

    Tree &tree_;
    Vector<Root> roots_;
    Vector<Size> sizes_;
    Vector<Pointer> pointers_;
    bool busy_ = false;            // handle or update runs
};

}  // namespace finlet

#endif
