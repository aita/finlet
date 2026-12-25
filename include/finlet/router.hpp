/*
 * Input for the control tree: which control is under a pointer, which holds its
 * buttons, which has the focus, and the events they get.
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
 * Phases, as in the DOM: down, up, click, drag, drag_start, long_press, wheel and
 * drag_over first go down the tree, from the root to the control they are for
 * (Phase::capture), then to that control (Phase::target), then back up
 * (Phase::bubble). True from any of them stops the event there. The others go to
 * their control alone.
 *
 * Who takes a drag: once a held pointer went Gestures::drag_distance from its
 * press, drag_start goes through the phases, and the control that handles it owns
 * the drag. An ancestor that does (a scroll, ahead of the control pressed or after
 * it did not want the drag) becomes the holder, and the old one gets cancel.
 *
 * Drag and drop: `start_drag`, usually in a drag_start or long_press. The controls
 * under the pointer, from the root down, get drag_enter and drag_leave; drag_over
 * asks them, in phases, and the one that returns true is the drop target. At the
 * release it gets drop, then the ones under the pointer drag_leave, then the source
 * drag_end.
 *
 * Focus: one control of each window may have it, and gets that window's keys and
 * text. A press gives it to the control pressed, or the nearest one around it that is
 * focusable; one that nothing there takes leaves it where it was. A control that is
 * hidden, disabled or outside a modal root loses it, with a blur. A scroll around the
 * control that gets it brings it into view.
 *
 * A key_down goes, until something takes it, to
 *   1. a drag and drop, which Escape ends;
 *   2. the focused control and the ones around it: a `key`, in phases;
 *   3. the shortcuts (shortcut.hpp);
 *   4. the focus: Tab and Shift+Tab move it in tree order, the arrows from the focused
 *      control to the nearest one that way; Enter and Space make a `confirm`, Escape a
 *      `dismiss`. (Not with Ctrl, Alt or Super held.)
 * A held key repeats the first three and the moves, but confirms and dismisses once.
 *
 * Handlers may do anything to the tree and to the router's roots, windows and
 * captures; they must not call `handle` or `update` (those then do nothing).
 */
#ifndef FINLET_ROUTER_HPP
#define FINLET_ROUTER_HPP

#include <cstdint>
#include <optional>
#include <string_view>

#include "finlet/control.hpp"
#include "finlet/input.hpp"
#include "finlet/memory.hpp"
#include "finlet/shortcut.hpp"
#include "finlet/types.hpp"

namespace finlet {

enum class ControlEventKind : std::uint8_t {
    enter,    // the pointer came over it (not over a control inside it)
    exit,     // the pointer left it: one for each enter, unless it left the tree or was destroyed
    down,     // a button was pressed over it; it holds the button now
    up,       // the button it holds was released, anywhere
    click,    // ... over it, after its up, unless the press was taken away
    drag,     // the pointer moved while it holds the button, from the first pixel (after a drag_start)
    cancel,   // the button was taken from it: no up or click will come; undo what the press began
    wheel,    // the wheel turned over it: delta
    drag_start,   // the held pointer went far enough from the press to be a drag: true takes it
    long_press,   // a finger rested on it (pos: where it was pressed); true: the press makes no click
    // Drag and drop: payload and source say what is carried.
    drag_enter,   // it came over the control or one inside it, whether or not the control would accept it
    drag_over,    // it moved over it: true accepts it, which makes the control the drop target
    drag_leave,   // one for each drag_enter: it left, or the drag ended (after the drop)
    drop,         // released, on the drop target; true: it took the payload
    drag_end,     // to the source, last: accepted says whether a target took it
    // The focus and the keys. They have no pos.
    focus,        // it got the focus
    blur,         // it lost it: one for each focus, unless it was destroyed
    key,          // a key was pressed, or repeats: key, codepoint, repeat. In phases
    key_up,       // a key whose press the UI took was released. In phases
    confirm,      // Enter or Space with the focus on it: press it. In phases, without the bubble
    dismiss,      // Escape: close it, give it up. In phases
    text,         // text was entered: text. In phases
    composition,  // an input method composes: text, cursor, selection_length. In phases
    // Files dragged in from outside. They have a pos, but no pointer: the system has it.
    files_over,   // they came or moved over it: true accepts them, which makes it their target. In phases;
                  // when nobody under them does, the window's other roots are asked too
    files_leave,  // to the target: they left it, or were dropped (after the drop)
    files_drop,   // to the target: text, their paths, each on a line
};

enum class Phase : std::uint8_t { capture, target, bubble };

struct ControlEvent {
    ControlEventKind kind = ControlEventKind::enter;
    Phase phase = Phase::target;
    Vec2 pos = vec2(0.0f, 0.0f);     // the pointer, in the space of the control that gets the event
    WindowId window = 0;
    std::uint64_t pointer = 0;       // as Event::pointer
    PointerKind pointer_kind = PointerKind::mouse;
    PointerButton button = PointerButton::none;   // of a press: down to cancel, drag_start, long_press, drag and drop
    ControlId target;                // the control the event is for (in capture and bubble: one inside)
    Vec2 start = vec2(0.0f, 0.0f);   // where the press began, in the same space as pos (no press: pos)
    std::uint32_t clicks = 0;        // of a press: 1, 2 for the second of a double click, and so on
    Vec2 delta = vec2(0.0f, 0.0f);   // wheel: lines, as Event::delta (positive y scrolls up)
    bool precise = false;            // wheel
    float pressure = 0.0f;
    std::uint16_t mods = mod_none;
    double time = 0.0;               // Event::time; for an event `update` made, that of the pointer's last
                                     // (long_press: update's)
    std::uint64_t payload = 0;       // drag and drop: as given to start_drag
    ControlId source;                // drag and drop: the control that started it
    bool accepted = false;           // drag_end
    Key key = Key::unknown;          // key, key_up
    char32_t codepoint = 0;          // key, key_up: as Event::codepoint
    bool repeat = false;             // key: held down and repeating
    std::string_view text;           // text, composition, files_drop: UTF-8, valid while the handler runs
    std::int32_t cursor = 0;         // composition: as in Event
    std::int32_t selection_length = 0;
};

/* When a press is a drag, a double click or a long press. Lengths in logical pixels
   of the window, times in seconds. */
struct Gestures {
    float drag_distance = 5.0f;
    float touch_drag_distance = 10.0f;    // a finger wobbles more
    double click_time = 0.4;              // between the presses of a double click
    float click_distance = 4.0f;          // ... along each axis
    float touch_click_distance = 20.0f;   // a finger does not come down twice at the same place
    double long_press_time = 0.5;
};

/* A drag and drop that runs. */
struct CarriedDrag {
    std::uint64_t pointer = 0;
    ControlId source;
    std::uint64_t payload = 0;
    WindowId window = 0;
    Vec2 pos = vec2(0.0f, 0.0f);   // the pointer, in the window: where to draw what is carried
    ControlId target;              // the control that would get the drop, or none
};

class Router {
public:
    /* The tree must outlive the router. */
    explicit Router(Tree &tree) noexcept : tree_(tree) {}
    ~Router();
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
    bool shows(Control &control) const noexcept { return window_of(control).has_value(); }
    /* The window it is shown in, or none. */
    std::optional<WindowId> window_of(Control &control) const noexcept;

    /* Lays out the window's roots that need it. Whether one did. */
    bool layout(WindowId window);

    // ---- input ----
    /* Gives the UI one event. Whether the UI took it: a press or a wheel over a
       control (or anywhere, under a modal root), and the moves, release and cancel
       of a press it took; a key or text something took, and the repeats and the
       release of such a key. A program that has other uses for input (a game) leaves
       those events alone. */
    bool handle(const Event &event);
    /* Once a frame, before drawing: lays out every window, gives up presses and the
       focus of controls that were hidden or disabled, and looks again at what is under each pointer
       (controls move under a pointer that rests). `time` is now, on the clock of
       Event::time: a finger that rested long enough makes a long_press. */
    void update(double time);
    /* When `update` has something to do though no event came (a long press falls
       due), for a program that sleeps between events. */
    std::optional<double> next_update() const noexcept;

    const Gestures &gestures() const noexcept { return gestures_; }
    void set_gestures(const Gestures &g) noexcept { gestures_ = g; }

    /* The topmost control at a point of the window, as of the last layout. */
    Control *hit_test(WindowId window, Vec2 p) const;

    // ---- pointers ----
    /* The control under the pointer, or null. */
    Control *hovered(std::uint64_t pointer = 0) const noexcept;
    /* Where a pointer is, in a window's space; nothing when it is not over that window. */
    std::optional<Vec2> position(WindowId window = 0, std::uint64_t pointer = 0) const noexcept;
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

    // ---- drag and drop ----
    /* Starts one that follows a button of the pointer that `source` holds; the press
       then makes no click. While drag_start or long_press is given, an ancestor of
       the control it is for may be the source: it takes the button. False when the
       source holds no button, is disabled or not shown, or the pointer carries
       something already.
       `payload` is the program's number for what is carried; what it stands for is no
       longer needed at the source's drag_end, or when the source is destroyed. The
       drag follows the button, not the hold: a source may be hidden meanwhile. One
       that leaves the tree or its window cancels it. */
    bool start_drag(Control &source, std::uint64_t payload, std::uint64_t pointer = 0);
    /* Ends it without a drop (Escape). Whether there was one. */
    bool cancel_drag(std::uint64_t pointer = 0);
    /* The ones that run: to draw what they carry, over every root. */
    Vector<CarriedDrag> drags() const;
    /* Whether one that the control started runs. */
    bool dragging(const Control &control) const noexcept;

    // ---- the focus ----
    /* The window's focused control, or null. */
    Control *focused(WindowId window = 0) const noexcept;
    bool is_focused(const Control &control) const noexcept;
    /* Gives a control its window's focus. False when it cannot have it: not focusable,
       disabled, not shown, or outside the window's modal root. */
    bool focus(Control &control);
    void clear_focus(WindowId window = 0);
    /* Whether to draw a focus ring: the last input was a key, not a press. */
    bool focus_visible() const noexcept { return by_keys_; }

    /* What the keys do, for other devices (a gamepad). Whether anything did it. */
    bool focus_next(WindowId window = 0, bool back = false);
    bool move_focus(WindowId window, Arrow arrow);   // from the focused control
    bool confirm(WindowId window = 0);
    bool dismiss(WindowId window = 0);

    Shortcuts &shortcuts() noexcept { return shortcuts_; }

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
        basic::Vec2 start;         // where and when it began
        double time = 0.0;
        std::uint32_t clicks = 1;
        bool started = false;      // drag_start was sent
        bool rested = false;       // long_press was sent
        bool no_click = false;
    };
    struct Drag {
        std::uint64_t serial = 0;
        ControlId source;
        std::uint64_t payload = 0;
        PointerButton button = PointerButton::none;
        Vector<ControlId> over;    // got drag_enter, from the root down
        ControlId under;           // the topmost control, when they were asked last
        ControlId target;
        bool fresh = true;         // nobody was asked yet
    };
    /* The last press, for click counts. */
    struct Click {
        ControlId control;
        WindowId window = 0;
        PointerKind kind = PointerKind::mouse;
        PointerButton button = PointerButton::none;
        basic::Vec2 pos;
        double time = 0.0;
        std::uint32_t count = 0;
    };
    struct Focus {
        WindowId window = 0;
        ControlId control;
    };
    /* A key that is down and whose press the UI took. */
    struct HeldKey {
        WindowId window = 0;
        Key key = Key::unknown;
    };
    /* The drag_start or long_press being given. */
    struct Gesture {
        std::uint64_t pointer = 0;
        PointerButton button = PointerButton::none;
        ControlId target;          // none: neither is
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
        std::optional<Drag> drag;
    };
    struct Busy;

    // A handler may change any of the vectors: nothing below keeps a pointer into
    // them, or to a Control, over a call of `send` or `dispatch`.
    Pointer *find(std::uint64_t pointer) noexcept;
    const Pointer *find(std::uint64_t pointer) const noexcept;
    static Press *find(Pointer &p, PointerButton button) noexcept;
    Control *live(ControlId id) const noexcept;
    // (In an event not sent yet, `start` is in the window's space.)
    static ControlEvent event_of(const Pointer &p, ControlEventKind kind, const Press *press = nullptr);
    static ControlEvent event_of(const Pointer &p, ControlEventKind kind, const Drag &drag);

    void note_states(ControlId id);
    void note_input(bool by_keys);
    static bool send(Control &c, ControlEvent e, Phase phase, basic::Vec2 at);
    ControlId dispatch(Control &target, ControlEvent e, basic::Vec2 at, bool bubble = true);   // who handled it

    void give(std::uint64_t pointer, PointerButton button, ControlId to);
    void drop_press(std::uint64_t pointer, PointerButton button);
    Control *usable_holder(std::uint64_t pointer, PointerButton button);
    void hover(std::uint64_t pointer);
    void leave(std::uint64_t pointer);
    void end(std::uint64_t pointer);

    std::uint32_t count_click(const Event &e, ControlId target);
    ControlId gesture(std::uint64_t pointer, PointerButton button, Control &target, const ControlEvent &e,
                      basic::Vec2 at);
    void drag_press(std::uint64_t pointer, PointerButton button);
    void rest_press(std::uint64_t pointer, PointerButton button, double time);
    Drag *find_drag(std::uint64_t pointer, std::uint64_t serial) noexcept;
    void drag_over(std::uint64_t pointer);
    void end_drag(std::uint64_t pointer, bool drop);

    bool may_focus(const Control &c, WindowId window) const noexcept;
    void set_focus(WindowId window, ControlId to);
    Control *usable_focus(WindowId window);
    Vector<ControlId> focus_order(WindowId window) const;
    bool give_focused(WindowId window, ControlEvent e, bool bubble = true);
    bool key_down(const Event &e);
    bool key_up(const Event &e);
    bool typed(const Event &e);
    bool files(const Event &e);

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
    Gestures gestures_;
    Click last_click_;
    Gesture gesture_;
    Vector<Focus> focuses_;
    Vector<HeldKey> keys_;
    ControlId files_;              // accepted the files that are over it
    Shortcuts shortcuts_;
    bool by_keys_ = false;
    std::uint64_t last_drag_ = 0;  // Drag::serial
    bool busy_ = false;            // handle or update runs
};

}  // namespace finlet

#endif
