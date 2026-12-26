// The windowing library on X11: Linux and the BSDs, and Wayland's desktops through XWayland.
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <clocale>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <iterator>
#include <utility>

#include "finlet/window.hpp"
#include "xlib.hpp"

namespace finlet {

namespace {

using x11::Id;
using x11::XEvent;

/* Physical keys. The server's codes are the kernel's (evdev) and 8, on Linux and in XWayland. */
Key key_of(unsigned code) noexcept {
    static constexpr Key plain[] = {
        Key::unknown, Key::escape, Key::digit1, Key::digit2, Key::digit3, Key::digit4, Key::digit5, Key::digit6,
        Key::digit7, Key::digit8, Key::digit9, Key::digit0, Key::minus, Key::equals, Key::backspace, Key::tab,
        Key::q, Key::w, Key::e, Key::r, Key::t, Key::y, Key::u, Key::i, Key::o, Key::p, Key::left_bracket,
        Key::right_bracket, Key::enter, Key::left_ctrl, Key::a, Key::s, Key::d, Key::f, Key::g, Key::h, Key::j,
        Key::k, Key::l, Key::semicolon, Key::apostrophe, Key::grave, Key::left_shift, Key::backslash, Key::z,
        Key::x, Key::c, Key::v, Key::b, Key::n, Key::m, Key::comma, Key::period, Key::slash, Key::right_shift,
        Key::kp_multiply, Key::left_alt, Key::space, Key::caps_lock, Key::f1, Key::f2, Key::f3, Key::f4, Key::f5,
        Key::f6, Key::f7, Key::f8, Key::f9, Key::f10, Key::num_lock, Key::scroll_lock, Key::kp_7, Key::kp_8,
        Key::kp_9, Key::kp_minus, Key::kp_4, Key::kp_5, Key::kp_6, Key::kp_plus, Key::kp_1, Key::kp_2, Key::kp_3,
        Key::kp_0, Key::kp_period, Key::unknown, Key::lang2, Key::backslash, Key::f11, Key::f12,
        Key::international1, Key::unknown, Key::unknown, Key::international4, Key::international2,
        Key::international5, Key::unknown, Key::kp_enter, Key::right_ctrl, Key::kp_divide, Key::print_screen,
        Key::right_alt, Key::unknown, Key::home, Key::up, Key::page_up, Key::left, Key::right, Key::end, Key::down,
        Key::page_down, Key::insert, Key::delete_};
    static_assert(std::size(plain) == 112);
    if (code < 8) return Key::unknown;
    code -= 8;
    if (code < std::size(plain)) return plain[code];
    if (code >= 183 && code <= 194) return static_cast<Key>(static_cast<unsigned>(Key::f13) + code - 183);
    switch (code) {
    case 119: return Key::pause;
    case 122: return Key::lang1;
    case 123: return Key::lang2;
    case 124: return Key::international3;
    case 125: return Key::left_super;
    case 126: return Key::right_super;
    case 127: return Key::application;
    default: return Key::unknown;
    }
}

std::uint16_t modifiers(unsigned state) noexcept {
    std::uint16_t m = mod_none;
    if (state & x11::shift_mask) m |= mod_shift;
    if (state & x11::control_mask) m |= mod_ctrl | mod_primary;
    if (state & x11::alt_mask) m |= mod_alt;
    if (state & x11::super_mask) m |= mod_super;
    return m;
}
/* The ones that a key is itself: an event's state is the one before it. */
std::uint16_t modifier_of(Key k) noexcept {
    switch (k) {
    case Key::left_shift: case Key::right_shift: return mod_shift;
    case Key::left_ctrl: case Key::right_ctrl: return mod_ctrl | mod_primary;
    case Key::left_alt: return mod_alt;
    case Key::left_super: case Key::right_super: return mod_super;
    default: return mod_none;
    }
}

void add_utf8(std::string &out, char32_t c) {
    auto put = [&out](char32_t byte) { out += static_cast<char>(byte); };
    if (c < 0x80) return put(c);
    if (c < 0x800) return put(0xC0 | c >> 6), put(0x80 | (c & 63));
    if (c < 0x10000) return put(0xE0 | c >> 12), put(0x80 | (c >> 6 & 63)), put(0x80 | (c & 63));
    put(0xF0 | c >> 18), put(0x80 | (c >> 12 & 63)), put(0x80 | (c >> 6 & 63)), put(0x80 | (c & 63));
}

/* A cursor's name in a theme, and its shape in X's own font. */
std::pair<const char *, unsigned> system_cursor(Cursor c) noexcept {
    switch (c) {
    case Cursor::text: return {"text", 152};
    case Cursor::pointer: return {"pointer", 60};
    case Cursor::crosshair: return {"crosshair", 34};
    case Cursor::move: return {"all-scroll", 52};
    case Cursor::not_allowed: return {"not-allowed", 0};
    case Cursor::wait: return {"wait", 150};
    case Cursor::progress: return {"progress", 150};
    case Cursor::resize_ew: return {"ew-resize", 108};
    case Cursor::resize_ns: return {"ns-resize", 116};
    case Cursor::resize_nwse: return {"nwse-resize", 134};
    case Cursor::resize_nesw: return {"nesw-resize", 136};
    default: return {"default", 68};
    }
}

// ---- other programs ----

bool on_path(const char *program) {
    const char *all = std::getenv("PATH");
    for (std::string_view rest = all ? all : ""; !rest.empty();) {
        std::size_t colon = rest.find(':');
        std::string path(rest.substr(0, colon));
        rest = colon == std::string_view::npos ? std::string_view() : rest.substr(colon + 1);
        if (!path.empty() && access((path + "/" + program).c_str(), X_OK) == 0) return true;
    }
    return false;
}

/* Starts one, with what it writes going to `out` where that is not -1. As a grandchild nobody has
   to wait for (`alone`), or as a child, whose number this gives. -1 when it could not. */
pid_t start(const Vector<std::string> &command, int out, bool alone) {
    Vector<char *> arguments;    // (made before the fork: after it, only simple calls are safe)
    for (const std::string &s : command) arguments.push_back(const_cast<char *>(s.c_str()));
    arguments.push_back(nullptr);
    pid_t child = fork();
    if (child != 0) {
        if (alone && child > 0)
            while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
        return child;
    }
    if (alone) {
        setsid();
        if (fork() != 0) _exit(0);
    }
    if (out >= 0) dup2(out, 1);
    execvp(arguments[0], arguments.data());
    _exit(127);
}

class X11 final : public WindowSystem {
public:
    X11();
    ~X11() override;
    bool usable() const noexcept { return display_ != nullptr; }

    bool open(const WindowDesc &desc) override;
    bool poll(Event &out) override;
    bool wait(double seconds) override;
    double now() const override;
    /* (X keeps no program from its loop.) */
    void set_frame(Frame, void *) override {}
    basic::Vec2 window_size(WindowId window) const override;
    float window_scale(WindowId window) const override;
    Pixels framebuffer_size(WindowId window) const override;
    bool window_shown(WindowId window) const override;
    NativeWindow native(WindowId window) const override;
    Vector<std::string> ask_files(const FileDialog &dialog) override;
    std::optional<std::string> answer_of(const Vector<std::string> &command);

    PlatformCapabilities capabilities() const override { return {true, true, true}; }
    void request_clipboard_text(WindowId window) override;
    void set_clipboard_text(std::string_view text) override;
    bool request_clipboard_image(WindowId window) override;
    bool set_clipboard_image(const ClipboardImage &image) override;
    void set_cursor(WindowId window, Cursor cursor) override;
    void start_text_input(WindowId window, TextInputKind kind, basic::Rect caret) override;
    void stop_text_input(WindowId window) override;
    basic::Rect work_area(WindowId window) override;
    bool map_point(WindowId from, WindowId to, basic::Vec2 &at) override;
    WindowId create_window(const WindowDesc &desc) override;
    void destroy_window(WindowId window) override;
    void set_window_rect(WindowId window, basic::Rect rect) override;
    void set_window_title(WindowId window, std::string_view title) override;
    void focus_window(WindowId window) override;
    bool open_url(std::string_view url) override;
    void wake() override;

private:
    struct Point {
        int x = 0, y = 0;
    };
    struct Win {
        X11 *system = nullptr;
        WindowId id = 0;
        Id xid = 0;
        WindowId parent = 0;
        bool popup = false, resizable = true;
        int width = 1, height = 1;       // pixels
        Point origin;                    // its top-left corner on the screen, as of the last move
        bool mapped = false, minimized = false;
        Cursor cursor = Cursor::arrow;
        bool inside = false;             // the mouse is
        bool away = false;               // it left during a press
        unsigned buttons = 0;            // of the mouse, held: a bit each
        bool focused = false;
        bool text_input = false;
        TextInputKind text_kind = TextInputKind::text;
        basic::Rect caret;
        x11::InputContext *context = nullptr;
        bool composing = false;
        std::u32string composed;         // what an input method shows
        Vector<unsigned long> marks;     // and how, a character each
        int composed_caret = 0;
    };
    /* A device of the pointer: a mouse, a pen, a touch screen. */
    struct Device {
        struct Scroll {
            int number = -1;
            double increment = 1.0, last = 0.0;
        };
        int id = 0;
        Scroll up, side;                 // finer than a wheel's notches
        int pressure = -1;               // the axis, of a pen
        double least = 0.0, most = 1.0, pressed = 0.0;
        std::uint64_t pointer = 0;       // Finlet's id of the pen, while it is near
        bool down = false;               // the pen touches
    };
    struct Finger {
        int touch = 0;
        std::uint64_t pointer = 0;
        WindowId window = 0;
    };

    Win *find(WindowId id) noexcept;
    const Win *find(WindowId id) const noexcept { return const_cast<X11 *>(this)->find(id); }
    Win *find_x(Id xid) noexcept;
    Id atom(const char *name) { return x.XInternAtom(display_, name, 0); }
    WindowId make(const WindowDesc &desc, WindowId id);
    void remove(Win &w);
    void hints(const Win &w, bool placed, Point at);
    void set_property(Id window, Id name, Id type, const Vector<unsigned long> &values);
    /* A property's 32-bit values, or its bytes. */
    Vector<unsigned long> values(Id window, Id name);
    std::string bytes(Id window, Id name, bool remove, Id *type = nullptr);
    bool to_screen(const Win &w, Point &at);
    void placed(Win &w);
    void read_scale();
    bool supported(Id what);
    bool hides_tools();

    Event event(const Win &w, EventType type, x11::Time time = 0);
    double time_of(x11::Time t);
    basic::Vec2 logical(double px, double py) const noexcept {
        return {static_cast<float>(px / scale_), static_cast<float>(py / scale_)};
    }
    int pixels(float v) const noexcept {
        return static_cast<int>(std::lround(std::clamp(v, -30000.0f, 30000.0f) * scale_));
    }
    void handle(XEvent &e);
    void property_changed(const x11::PropertyEvent &e);
    void message(Win &w, const x11::ClientMessageEvent &e);
    void mouse(Win &w, EventType type, PointerButton button, basic::Vec2 pos, unsigned state, x11::Time time);
    void leave(Win &w, x11::Time time);
    bool pen_down() const {
        return std::any_of(devices_.begin(), devices_.end(), [](const Device &d) { return d.down; });
    }
    void wheel(Win &w, basic::Vec2 by, basic::Vec2 pos, unsigned state, x11::Time time, bool precise);
    void button(Win &w, bool down, unsigned number, basic::Vec2 pos, unsigned state, x11::Time time);
    void device_event(const x11::DeviceEvent &e);
    void read_devices();
    void key(Win &w, bool down, x11::InputEvent &e, bool filtered);
    char32_t character(x11::KeySym s) const;

    void open_input_method();
    void make_context(Win &w);
    void end_context(Win &w);
    void place_input_method(Win &w);
    void tell_composition(Win &w);

    void give_clipboard(const x11::SelectionRequestEvent &e);
    void take_clipboard(const x11::SelectionEvent &e);
    void clipboard_came(std::string text);
    void own_clipboard(std::string what, bool image);
    void image_came(std::string file);
    void drag_message(Win &w, const x11::ClientMessageEvent &e);
    void dropped(const x11::SelectionEvent &e);
    void files(Win &w, EventType type, std::string paths = {});
    void tell_source(const char *what, long a, long b, long c);

    x11::Xlib x;
    x11::Display *display_ = nullptr;
    Id root_ = 0, helper_ = 0;          // (the helper has the clipboard)
    float scale_ = 1.0f;
    int wake_[2] = {-1, -1};
    Vector<std::unique_ptr<Win>> windows_;
    WindowId next_ = 1;
    Vector<Event> events_;
    std::size_t read_ = 0;              // events_ before it were given

    bool xinput_ = false;
    int xinput_code_ = 0;
    Vector<Device> devices_;
    Vector<Finger> fingers_;
    std::uint64_t next_pointer_ = 1;
    bool pen_last_ = false;             // the last to move the pointer

    x11::Time last_time_ = 0;           // of the user's last event
    double behind_ = 1.0e300, wrapped_ = 0.0;
    std::uint32_t last_ms_ = 0;
    Vector<unsigned> held_;             // keys, by code

    x11::InputMethod *method_ = nullptr;
    bool method_tried_ = false, method_composes_ = false;
    Vector<std::pair<Cursor, Id>> cursors_;

    bool owns_ = false;
    std::string clipboard_;             // a text, or a PNG file
    bool has_image_ = false;
    WindowId image_for_ = 0;            // who asked for a picture
    bool image_asked_ = false, image_in_parts_ = false;
    std::string image_parts_;
    Vector<WindowId> asking_;           // for the clipboard's text
    bool in_parts_ = false;
    double part_came_ = 0.0;
    std::string parts_;

    /* Files that another program drags over a window (the XDND protocol). */
    struct Drag {
        Id source = 0;                  // the other's window; 0: none
        WindowId window = 0;
        bool files = false;
        basic::Vec2 pos;
    };
    Drag drag_;
};

X11 *the = nullptr;
x11::ErrorHandler before = nullptr;

X11::X11() {
    if (the || !x.load() || !x.XInitThreads()) return;
    if (pipe(wake_) != 0) return;
    for (int f : wake_) {
        fcntl(f, F_SETFL, O_NONBLOCK);
        fcntl(f, F_SETFD, FD_CLOEXEC);
    }
    display_ = x.XOpenDisplay(nullptr);
    if (!display_) return;
    the = this;
    // A window of another program may be gone when it is asked something. X's own handler would
    // end the program for it.
    before = x.XSetErrorHandler([](x11::Display *d, x11::ErrorEvent *e) {
        return the && d != the->display_ && before ? before(d, e) : 0;
    });
    fcntl(x.XConnectionNumber(display_), F_SETFD, FD_CLOEXEC);
    root_ = x.XRootWindow(display_, x.XDefaultScreen(display_));
    x.XSelectInput(display_, root_, x11::property_mask);
    x11::WindowAttributes a;
    a.event_mask = x11::property_mask;
    helper_ = x.XCreateWindow(display_, root_, -10, -10, 1, 1, 0, 0, 1, nullptr, x11::with_event_mask, &a);
    int known = 0;
    x.XkbSetDetectableAutoRepeat(display_, 1, &known);
    int first_event = 0, first_error = 0, major = 2, minor = 2;
    xinput_ = x.input && x.XQueryExtension(display_, "XInputExtension", &xinput_code_, &first_event, &first_error) &&
              x.XIQueryVersion(display_, &major, &minor) == 0 && (major > 2 || (major == 2 && minor >= 2));
    if (xinput_) read_devices();
    read_scale();
}

X11::~X11() {
    if (display_) {
        while (!windows_.empty()) remove(*windows_.back());
        if (method_) x.XCloseIM(method_);
        for (auto &[shape, id] : cursors_) x.XFreeCursor(display_, id);
        x.XDestroyWindow(display_, helper_);
        x.XSync(display_, 0);
        x.XSetErrorHandler(before);
        x.XCloseDisplay(display_);
        the = nullptr;
    }
    for (int f : wake_)
        if (f >= 0) close(f);
}

double X11::now() const {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1.0e-9;
}

/* The server's time on our clock: what came with the least delay tells how they differ. */
double X11::time_of(x11::Time t) {
    const double here = now();
    if (t == 0) return here;
    auto ms = static_cast<std::uint32_t>(t);
    if (ms < last_ms_ && last_ms_ - ms > 0x80000000u) wrapped_ += 4294967.296;    // (after 49 days)
    last_ms_ = ms;
    double there = wrapped_ + static_cast<double>(ms) * 0.001;
    behind_ = std::min(behind_, here - there);
    return there + behind_;
}

X11::Win *X11::find(WindowId id) noexcept {
    for (auto &w : windows_)
        if (w->id == id) return w.get();
    return nullptr;
}
X11::Win *X11::find_x(Id xid) noexcept {
    for (auto &w : windows_)
        if (w->xid == xid) return w.get();
    return nullptr;
}

Event X11::event(const Win &w, EventType type, x11::Time time) {
    Event e;
    e.type = type;
    e.window = w.id;
    e.time = time_of(time);
    return e;
}

// ---- properties ----

void X11::set_property(Id window, Id name, Id type, const Vector<unsigned long> &values) {
    x.XChangeProperty(display_, window, name, type, 32, 0, reinterpret_cast<const unsigned char *>(values.data()),
                      static_cast<int>(values.size()));
}

Vector<unsigned long> X11::values(Id window, Id name) {
    Id type = 0;
    int format = 0;
    unsigned long count = 0, after = 0;
    unsigned char *data = nullptr;
    Vector<unsigned long> out;
    if (x.XGetWindowProperty(display_, window, name, 0, 4096, 0, 0, &type, &format, &count, &after, &data) == 0 &&
        data && format == 32) {
        // (32 bits come as longs.)
        out.resize(count);
        if (count > 0) std::memcpy(out.data(), data, count * sizeof(unsigned long));
    }
    if (data) x.XFree(data);
    return out;
}

std::string X11::bytes(Id window, Id name, bool remove, Id *type_out) {
    std::string out;
    unsigned long after = 1;
    for (long offset = 0; after > 0;) {
        Id type = 0;
        int format = 0;
        unsigned long count = 0;
        unsigned char *data = nullptr;
        if (x.XGetWindowProperty(display_, window, name, offset, 1 << 18, 0, 0, &type, &format, &count, &after, &data) != 0)
            break;
        if (type_out) *type_out = type;
        if (data && format == 8) out.append(reinterpret_cast<const char *>(data), count);
        if (data) x.XFree(data);
        if (format != 8 || count == 0) break;
        offset += static_cast<long>(count / 4);
    }
    if (remove) x.XDeleteProperty(display_, window, name);
    return out;
}

/* Whether the window manager does something, by its hint's name. */
bool X11::supported(Id what) {
    Vector<unsigned long> all = values(root_, atom("_NET_SUPPORTED"));
    return std::find(all.begin(), all.end(), what) != all.end();
}

/* Weston (WSL's windows) never tells where a tool window is, so that nothing could be placed by it.
   There it goes as an ordinary one. */
bool X11::hides_tools() {
    const Vector<unsigned long> manager = values(root_, atom("_NET_SUPPORTING_WM_CHECK"));
    return !manager.empty() && bytes(manager[0], atom("_NET_WM_NAME"), false).starts_with("Weston");
}

/* The desktops keep the scale of all screens as the resource Xft.dpi. */
void X11::read_scale() {
    std::string all = bytes(root_, atom("RESOURCE_MANAGER"), false);
    float dpi = 96.0f;
    std::size_t at = all.starts_with("Xft.dpi:") ? 0 : all.find("\nXft.dpi:");
    if (at != std::string::npos) {
        // (Not by strtof, whose decimal point is the user's.)
        std::size_t i = all.find(':', at) + 1;
        while (i < all.size() && (all[i] == ' ' || all[i] == '\t')) ++i;
        float value = 0.0f;
        for (; i < all.size() && all[i] >= '0' && all[i] <= '9' && value < 10000.0f; ++i)
            value = value * 10.0f + static_cast<float>(all[i] - '0');
        if (value >= 48.0f && value <= 960.0f) dpi = value;
    }
    scale_ = dpi / 96.0f;
}

// ---- windows ----

bool X11::open(const WindowDesc &desc) {
    if (find(0)) return false;
    make(desc, 0);
    return find(0) != nullptr;
}

WindowId X11::create_window(const WindowDesc &desc) {
    if (desc.popup && !find(desc.parent)) return 0;
    WindowId id = make(desc, next_);
    if (id) ++next_;
    return id;
}

void X11::hints(const Win &w, bool placed, Point at) {
    x11::SizeHints h;
    // The position is the contents', not the frame's.
    h.flags = x11::SizeHints::program_size | x11::SizeHints::gravity;
    h.win_gravity = 10;    // static
    h.width = w.width;
    h.height = w.height;
    if (placed) {
        h.flags |= x11::SizeHints::user_position | x11::SizeHints::program_position;
        h.x = at.x;
        h.y = at.y;
    }
    if (!w.resizable) {
        h.flags |= x11::SizeHints::min_size | x11::SizeHints::max_size;
        h.min_width = h.max_width = w.width;
        h.min_height = h.max_height = w.height;
    }
    x.XSetWMNormalHints(display_, w.xid, &h);
}

bool X11::to_screen(const Win &w, Point &at) {
    Id child = 0;
    return x.XTranslateCoordinates(display_, w.xid, root_, at.x, at.y, &at.x, &at.y, &child) != 0;
}

WindowId X11::make(const WindowDesc &desc, WindowId id) {
    Win *parent = id == 0 ? nullptr : find(desc.parent);
    auto w = std::make_unique<Win>();
    w->system = this;
    w->id = id;
    w->parent = desc.parent;
    w->popup = desc.popup;
    w->resizable = desc.resizable;
    w->width = std::max(1, pixels(desc.rect.w));
    w->height = std::max(1, pixels(desc.rect.h));
    Point at{pixels(desc.rect.x), pixels(desc.rect.y)};
    const bool placed = parent || desc.popup || at.x != 0 || at.y != 0;
    if (parent) to_screen(*parent, at);
    w->origin = at;

    x11::WindowAttributes a;
    a.bit_gravity = 1;    // what was drawn stays in its corner until the next frame
    a.override_redirect = desc.popup;
    a.event_mask = x11::key_press_mask | x11::key_release_mask | x11::enter_mask | x11::leave_mask |
                   x11::exposure_mask | x11::structure_mask | x11::focus_mask | x11::property_mask;
    if (!xinput_) a.event_mask |= x11::button_press_mask | x11::button_release_mask | x11::motion_mask;
    w->xid = x.XCreateWindow(display_, root_, at.x, at.y, static_cast<unsigned>(w->width),
                             static_cast<unsigned>(w->height), 0, 0, 1, nullptr,
                             x11::with_back_pixmap | x11::with_bit_gravity | x11::with_override_redirect |
                                 x11::with_event_mask,
                             &a);
    if (!w->xid) return 0;
    if (xinput_) {
        unsigned char bits[3] = {};
        for (int code : {x11::xi_button_press, x11::xi_button_release, x11::xi_motion, x11::xi_touch_begin,
                         x11::xi_touch_update, x11::xi_touch_end})
            bits[code / 8] = static_cast<unsigned char>(bits[code / 8] | 1 << code % 8);
        x11::DeviceMask mask{x11::all_masters, sizeof bits, bits};
        x.XISelectEvents(display_, w->xid, &mask, 1);
    }

    const Id atoms = 4, cardinal = 6;    // (as X has them)
    const char *type = desc.popup                     ? "_NET_WM_WINDOW_TYPE_POPUP_MENU"
                       : desc.tool && !hides_tools() ? "_NET_WM_WINDOW_TYPE_UTILITY"
                                                      : "_NET_WM_WINDOW_TYPE_NORMAL";
    set_property(w->xid, atom("_NET_WM_WINDOW_TYPE"), atoms, {atom(type)});
    set_property(w->xid, atom("_NET_WM_PID"), cardinal, {static_cast<unsigned long>(getpid())});
    if (parent && (desc.popup || desc.tool || desc.parent != 0)) {
        x.XSetTransientForHint(display_, w->xid, parent->xid);
        if (!desc.popup) set_property(w->xid, atom("_NET_WM_STATE"), atoms, {atom("_NET_WM_STATE_SKIP_TASKBAR")});
    }
    if (!desc.popup) {
        if (!desc.decorated) {
            const Id motif = atom("_MOTIF_WM_HINTS");
            set_property(w->xid, motif, motif, {2, 0, 0, 0, 0});
        }
        set_property(w->xid, atom("XdndAware"), atoms, {5});    // (the protocol's version)
        Id protocols[] = {atom("WM_DELETE_WINDOW"), atom("_NET_WM_PING")};
        x.XSetWMProtocols(display_, w->xid, protocols, 2);
        x11::WmHints wm;
        wm.flags = 1 | 2;    // it takes the keyboard, and starts shown
        wm.input = 1;
        wm.initial_state = 1;
        x.XSetWMHints(display_, w->xid, &wm);
        hints(*w, placed, at);
    }
    const Id xid = w->xid;
    windows_.push_back(std::move(w));
    set_window_title(id, desc.title);
    x.XMapRaised(display_, xid);
    x.XFlush(display_);
    return id;
}

void X11::remove(Win &w) {
    end_context(w);
    x.XDestroyWindow(display_, w.xid);
    x.XFlush(display_);
    std::erase_if(fingers_, [&w](const Finger &f) { return f.window == w.id; });
    std::erase(asking_, w.id);
    std::erase_if(windows_, [&w](const auto &p) { return p.get() == &w; });
}

void X11::destroy_window(WindowId window) {
    if (window == 0 || !find(window)) return;
    for (;;) {
        auto child = std::find_if(windows_.begin(), windows_.end(),
                                  [window](const auto &w) { return w->id != 0 && w->parent == window; });
        if (child == windows_.end()) break;
        destroy_window((*child)->id);
    }
    if (Win *w = find(window)) remove(*w);
    events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(read_));
    read_ = 0;
    std::erase_if(events_, [window](const Event &e) { return e.window == window; });
}

basic::Vec2 X11::window_size(WindowId window) const {
    const Win *w = find(window);
    return w ? logical(w->width, w->height) : basic::Vec2{};
}
float X11::window_scale(WindowId window) const { return find(window) ? scale_ : 1.0f; }
WindowSystem::Pixels X11::framebuffer_size(WindowId window) const {
    const Win *w = find(window);
    if (!w) return {};
    return {static_cast<std::uint32_t>(w->width), static_cast<std::uint32_t>(w->height)};
}
bool X11::window_shown(WindowId window) const {
    const Win *w = find(window);
    return w && w->mapped && !w->minimized;
}
NativeWindow X11::native(WindowId window) const {
    const Win *w = find(window);
    if (!w) return {};
    return {NativeWindow::Kind::x11, reinterpret_cast<void *>(static_cast<std::uintptr_t>(w->xid)), display_};
}

void X11::set_window_rect(WindowId window, basic::Rect rect) {
    Win *w = find(window);
    if (!w) return;
    Point at{pixels(rect.x), pixels(rect.y)};
    if (const Win *parent = window == 0 ? nullptr : find(w->parent)) to_screen(*parent, at);
    int width = std::max(1, pixels(rect.w)), height = std::max(1, pixels(rect.h));
    if (w->popup) {
        // Nobody else has a say in it: it is so at once.
        const bool resized = width != w->width || height != w->height;
        w->width = width;
        w->height = height;
        if (resized) {
            Event e = event(*w, EventType::window_resize);
            e.size = window_size(window);
            events_.push_back(e);
        }
    } else {
        Win wanted;
        wanted.xid = w->xid;
        wanted.resizable = w->resizable;
        wanted.width = width;
        wanted.height = height;
        hints(wanted, true, at);
    }
    x.XMoveResizeWindow(display_, w->xid, at.x, at.y, static_cast<unsigned>(width), static_cast<unsigned>(height));
    if (w->popup) placed(*w);
    x.XFlush(display_);
}

void X11::set_window_title(WindowId window, std::string_view title) {
    Win *w = find(window);
    if (!w) return;
    const Id utf8 = atom("UTF8_STRING");
    for (const char *name : {"_NET_WM_NAME", "WM_NAME"})
        x.XChangeProperty(display_, w->xid, atom(name), utf8, 8, 0, reinterpret_cast<const unsigned char *>(title.data()),
                          static_cast<int>(title.size()));
    x.XFlush(display_);
}

void X11::focus_window(WindowId window) {
    Win *w = find(window);
    if (!w || w->popup) return;
    const Id active = atom("_NET_ACTIVE_WINDOW");
    if (supported(active)) {
        XEvent e;
        e.message.type = x11::client_message;
        e.message.window = w->xid;
        e.message.message_type = active;
        e.message.format = 32;
        e.message.data[0] = 1;    // from a program
        e.message.data[1] = static_cast<long>(last_time_);
        x.XSendEvent(display_, root_, 0, x11::substructure_mask | x11::substructure_redirect_mask, &e);
    } else {
        x.XMapWindow(display_, w->xid);
        x.XRaiseWindow(display_, w->xid);
        if (w->mapped) x.XSetInputFocus(display_, w->xid, 2, 0);
    }
    x.XFlush(display_);
}

basic::Rect X11::work_area(WindowId window) {
    Win *w = find(window);
    if (!w) return {};
    Point origin;
    to_screen(*w, origin);
    const int screen = x.XDefaultScreen(display_);
    struct Box {
        int l, t, r, b;
    } area{0, 0, x.XDisplayWidth(display_, screen), x.XDisplayHeight(display_, screen)};
    // The screen that has its middle, or the one nearest to it.
    int count = 0;
    if (x11::MonitorInfo *all = x.randr ? x.XRRGetMonitors(display_, root_, 1, &count) : nullptr) {
        const int mx = origin.x + w->width / 2, my = origin.y + w->height / 2;
        long best = -1;
        for (int i = 0; i < count; ++i) {
            const x11::MonitorInfo &m = all[i];
            if (m.width <= 0 || m.height <= 0) continue;
            const long dx = std::max({m.x - mx, 0, mx - (m.x + m.width - 1)});
            const long dy = std::max({m.y - my, 0, my - (m.y + m.height - 1)});
            const long far = dx + dy;
            if (best >= 0 && far >= best) continue;
            best = far;
            area = {m.x, m.y, m.x + m.width, m.y + m.height};
        }
        x.XRRFreeMonitors(all);
    }
    // (Without the panels: one rectangle around all screens, for each desktop.)
    const Vector<unsigned long> free = values(root_, atom("_NET_WORKAREA"));
    const Vector<unsigned long> desktop = values(root_, atom("_NET_CURRENT_DESKTOP"));
    std::size_t at = desktop.empty() ? 0 : desktop[0] * 4;
    if (at + 4 > free.size()) at = 0;
    if (at + 4 <= free.size()) {
        auto n = [&](std::size_t i) { return static_cast<int>(free[at + i]); };
        const Box inner{std::max(area.l, n(0)), std::max(area.t, n(1)), std::min(area.r, n(0) + n(2)),
                        std::min(area.b, n(1) + n(3))};
        if (inner.r > inner.l && inner.b > inner.t) area = inner;
    }
    basic::Vec2 a = logical(area.l - origin.x, area.t - origin.y), b = logical(area.r - origin.x, area.b - origin.y);
    return {a.x, a.y, b.x - a.x, b.y - a.y};
}

bool X11::map_point(WindowId from, WindowId to, basic::Vec2 &at) {
    const Win *a = find(from), *b = find(to);
    if (!a || !b) return false;
    Point p{pixels(at.x), pixels(at.y)};
    Id child = 0;
    if (!x.XTranslateCoordinates(display_, a->xid, b->xid, p.x, p.y, &p.x, &p.y, &child)) return false;
    at = logical(p.x, p.y);
    return true;
}

/* A window moved: its popups go with it. */
void X11::placed(Win &w) {
    Point at;
    if (!to_screen(w, at)) return;
    const Point by{at.x - w.origin.x, at.y - w.origin.y};
    w.origin = at;
    if (by.x == 0 && by.y == 0) return;
    Event e = event(w, EventType::window_move);
    e.pos = logical(at.x, at.y);
    events_.push_back(e);
    for (const auto &p : windows_) {
        if (!p->popup || p->parent != w.id || p.get() == &w) continue;
        x.XMoveWindow(display_, p->xid, p->origin.x + by.x, p->origin.y + by.y);
    }
}

// ---- the loop ----

bool X11::poll(Event &out) {
    if (read_ == events_.size()) {
        events_.clear();
        read_ = 0;
        while (events_.empty() && x.XPending(display_) > 0) {
            XEvent e;
            x.XNextEvent(display_, &e);
            handle(e);
        }
        if (events_.empty()) return false;
    }
    out = std::move(events_[read_++]);
    return true;
}

bool X11::wait(double seconds) {
    if (read_ < events_.size() || x.XPending(display_) > 0) return true;
    pollfd files[] = {{x.XConnectionNumber(display_), POLLIN, 0}, {wake_[0], POLLIN, 0}};
    int ms = seconds < 0.0 ? -1 : static_cast<int>(std::min(std::ceil(seconds * 1000.0), 1.0e9));
    ::poll(files, 2, ms);
    char gone[64];
    while (read(wake_[0], gone, sizeof gone) > 0) {}
    return true;
}

void X11::wake() {
    const char one = 1;
    // (Full, it wakes the loop anyhow.)
    [[maybe_unused]] ssize_t n = write(wake_[1], &one, 1);
}

void X11::handle(XEvent &e) {
    if (xinput_ && e.type == x11::generic_event && e.cookie.extension == xinput_code_) {
        if (x.XGetEventData(display_, &e.cookie)) {
            const int what = e.cookie.evtype;
            if ((what >= x11::xi_button_press && what <= x11::xi_motion) ||
                (what >= x11::xi_touch_begin && what <= x11::xi_touch_end))
                device_event(*static_cast<const x11::DeviceEvent *>(e.cookie.data));
            x.XFreeEventData(display_, &e.cookie);
        }
        return;
    }
    // An input method sees every event first.
    const bool filtered = x.XFilterEvent(&e, 0) != 0;
    if (e.type == x11::mapping_notify) {
        x.XRefreshKeyboardMapping(&e);
        return;
    }
    if (e.type == x11::property_notify) property_changed(e.property);
    if (e.type == x11::selection_request) give_clipboard(e.request);
    if (e.type == x11::selection_notify) {
        if (e.selection.selection == atom("XdndSelection")) dropped(e.selection);
        else take_clipboard(e.selection);
    }
    if (e.type == x11::selection_clear && e.any.window == helper_) {
        owns_ = has_image_ = false;
        clipboard_.clear();
    }
    Win *w = find_x(e.any.window);
    if (!w) return;
    if (filtered && e.type != x11::key_press && e.type != x11::key_release) return;
    switch (e.type) {
    case x11::key_press:
    case x11::key_release:
        key(*w, e.type == x11::key_press, e.input, filtered);
        break;
    case x11::button_press:
    case x11::button_release:
        button(*w, e.type == x11::button_press, e.input.detail, logical(e.input.x, e.input.y), e.input.state, e.input.time);
        break;
    case x11::motion_notify:
        pen_last_ = false;
        mouse(*w, EventType::pointer_move, PointerButton::none, logical(e.input.x, e.input.y), e.input.state, e.input.time);
        break;
    case x11::enter_notify:
        if (e.crossing.mode == 1) break;    // (another program took the mouse, which did not move)
        if (xinput_) read_devices();        // what was scrolled elsewhere is not for this window
        w->away = false;
        if (!pen_last_)
            mouse(*w, EventType::pointer_move, PointerButton::none, logical(e.crossing.x, e.crossing.y), e.crossing.state,
                  e.crossing.time);
        break;
    case x11::leave_notify:
        if (e.crossing.mode == 1) break;
        // While a button is held the moves come here, wherever the mouse is.
        if (w->buttons || pen_down()) w->away = true;
        else leave(*w, e.crossing.time);
        break;
    case x11::focus_in:
    case x11::focus_out: {
        // (Not of a program that takes the keyboard for a moment, nor for the pointer's sake.)
        const bool in = e.type == x11::focus_in;
        if (e.focus.mode == 1 || e.focus.mode == 2 || e.focus.detail >= 5 || w->focused == in) break;
        w->focused = in;
        held_.clear();
        if (w->context && w->text_input) (in ? x.XSetICFocus : x.XUnsetICFocus)(w->context);
        events_.push_back(event(*w, in ? EventType::window_focus : EventType::window_blur));
        break;
    }
    case x11::expose:
        if (e.exposed.count == 0) events_.push_back(event(*w, EventType::window_restore));
        break;
    case x11::map_notify:
        w->mapped = true;
        events_.push_back(event(*w, EventType::window_restore));
        break;
    case x11::unmap_notify:
        w->mapped = false;
        if (w->buttons) {
            w->buttons = 0;
            events_.push_back(event(*w, EventType::pointer_cancel));
        }
        leave(*w, 0);
        events_.push_back(event(*w, EventType::window_minimize));
        break;
    case x11::configure_notify:
        if (!w->popup && (e.configure.width != w->width || e.configure.height != w->height)) {
            w->width = e.configure.width;
            w->height = e.configure.height;
            Event told = event(*w, EventType::window_resize);
            told.size = window_size(w->id);
            events_.push_back(told);
        }
        placed(*w);
        break;
    case x11::client_message:
        message(*w, e.message);
        break;
    default:
        break;
    }
}

void X11::message(Win &w, const x11::ClientMessageEvent &e) {
    if (e.message_type != atom("WM_PROTOCOLS")) return drag_message(w, e);
    if (static_cast<Id>(e.data[0]) == atom("WM_DELETE_WINDOW")) {
        events_.push_back(event(w, EventType::window_close));
    } else if (static_cast<Id>(e.data[0]) == atom("_NET_WM_PING")) {
        XEvent answer;    // still here
        answer.message = e;
        answer.message.window = root_;
        x.XSendEvent(display_, root_, 0, x11::substructure_mask | x11::substructure_redirect_mask, &answer);
    }
}

void X11::property_changed(const x11::PropertyEvent &e) {
    if (e.window == root_) {
        if (e.atom != atom("RESOURCE_MANAGER")) return;
        const float old = scale_;
        read_scale();
        if (scale_ == old) return;
        for (const auto &w : windows_) {
            Event told = event(*w, EventType::window_scale);
            told.scale = scale_;
            events_.push_back(told);
            told = event(*w, EventType::window_resize);    // the same pixels are another size
            told.size = window_size(w->id);
            events_.push_back(told);
        }
        return;
    }
    if (e.window == helper_) {
        // The clipboard's text comes in parts; an empty one ends it.
        const Id into = atom("FINLET_CLIPBOARD"), image = atom("FINLET_PICTURE");
        if (image_in_parts_ && e.atom == image && e.state == 0) {
            const std::string part = bytes(helper_, image, true);
            image_parts_ += part;
            if (part.empty()) image_came(std::exchange(image_parts_, {}));
            return;
        }
        if (!in_parts_ || e.atom != into || e.state != 0) return;
        std::string part = bytes(helper_, into, true);
        part_came_ = now();
        if (!part.empty()) {
            parts_ += part;
            return;
        }
        in_parts_ = false;
        clipboard_came(std::exchange(parts_, {}));
        return;
    }
    Win *w = find_x(e.window);
    const Id state = atom("WM_STATE"), net_state = atom("_NET_WM_STATE");
    if (!w || (e.atom != state && e.atom != net_state)) return;
    const Vector<unsigned long> s = values(w->xid, state), n = values(w->xid, net_state);
    const bool minimized =
        (!s.empty() && s[0] == 3) || std::find(n.begin(), n.end(), atom("_NET_WM_STATE_HIDDEN")) != n.end();
    if (minimized == w->minimized) return;
    w->minimized = minimized;
    events_.push_back(event(*w, minimized ? EventType::window_minimize : EventType::window_restore));
}

// ---- pointers ----

void X11::mouse(Win &w, EventType type, PointerButton button, basic::Vec2 pos, unsigned state, x11::Time time) {
    if (time) last_time_ = time;
    if (!w.inside && !w.away) {
        w.inside = true;
        Event e = event(w, EventType::pointer_enter, time);
        e.pos = pos;
        events_.push_back(e);
    }
    const unsigned bit = 1u << static_cast<unsigned>(button);
    if (type == EventType::pointer_down) {
        w.buttons |= bit;
    } else if (type == EventType::pointer_up) {
        if (!(w.buttons & bit)) return;
        w.buttons &= ~bit;
    }
    Event e = event(w, type, time);
    e.pos = pos;
    e.button = button;
    e.mods = modifiers(state);
    e.pressure = w.buttons ? 1.0f : 0.0f;
    events_.push_back(e);
    if (w.away && w.buttons == 0 && !pen_down()) leave(w, time);
}

void X11::leave(Win &w, x11::Time time) {
    w.away = false;
    if (w.inside) {
        w.inside = false;
        events_.push_back(event(w, EventType::pointer_leave, time));
    }
    for (Device &d : devices_) {
        d.down = false;
        if (d.pointer == 0) continue;
        Event e = event(w, EventType::pointer_leave, time);
        e.pointer = std::exchange(d.pointer, 0);
        e.kind = PointerKind::pen;
        events_.push_back(e);
    }
}

void X11::wheel(Win &w, basic::Vec2 by, basic::Vec2 pos, unsigned state, x11::Time time, bool precise) {
    Event e = event(w, EventType::wheel, time);
    e.pos = pos;
    e.delta = by;
    e.precise = precise;
    e.mods = modifiers(state);
    events_.push_back(e);
}

/* 1 to 3 and 8 and 9 are buttons; 4 to 7 a wheel's notches up, down, left and right. */
void X11::button(Win &w, bool down, unsigned number, basic::Vec2 pos, unsigned state, x11::Time time) {
    if (number >= 4 && number <= 7) {
        if (!down) return;
        basic::Vec2 by{number == 7 ? 1.0f : number == 6 ? -1.0f : 0.0f, number == 4 ? 1.0f : number == 5 ? -1.0f : 0.0f};
        wheel(w, by, pos, state, time, false);
        return;
    }
    const PointerButton b = number == 1   ? PointerButton::left
                            : number == 2 ? PointerButton::middle
                            : number == 3 ? PointerButton::right
                            : number == 8 ? PointerButton::x1
                            : number == 9 ? PointerButton::x2
                                          : PointerButton::none;
    if (b == PointerButton::none) return;
    pen_last_ = false;
    mouse(w, down ? EventType::pointer_down : EventType::pointer_up, b, pos, state, time);
}

void X11::read_devices() {
    int count = 0;
    x11::DeviceInfo *all = x.XIQueryDevice(display_, x11::all_devices, &count);
    if (!all) return;
    const Id pressure = atom("Abs Pressure");
    Vector<Device> found;
    for (int i = 0; i < count; ++i) {
        Device d;
        d.id = all[i].deviceid;
        bool touch = false;
        for (int c = 0; c < all[i].count; ++c) {
            const x11::AnyClass *any = all[i].classes[c];
            if (any->type == 8) touch = true;
            if (any->type == 3) {
                const auto &s = *static_cast<const x11::ScrollClass *>(any);
                if (s.increment != 0.0) (s.scroll_type == 1 ? d.up : d.side) = {s.number, s.increment, 0.0};
            }
        }
        for (int c = 0; c < all[i].count; ++c) {
            if (all[i].classes[c]->type != 2) continue;
            const auto &v = *static_cast<const x11::ValuatorClass *>(all[i].classes[c]);
            for (Device::Scroll *s : {&d.up, &d.side})
                if (s->number == v.number) s->last = v.value;
            if (!touch && v.label == pressure && v.max > v.min) {
                d.pressure = v.number;
                d.least = v.min;
                d.most = v.max;
                d.pressed = v.value;
            }
        }
        for (const Device &old : devices_)
            if (old.id == d.id) {
                d.pointer = old.pointer;
                d.down = old.down;
            }
        found.push_back(d);
    }
    x.XIFreeDeviceInfo(all);
    devices_ = std::move(found);
}

void X11::device_event(const x11::DeviceEvent &e) {
    Win *w = find_x(e.event);
    if (!w) return;
    const basic::Vec2 pos = logical(e.event_x, e.event_y);
    const auto state = static_cast<unsigned>(e.mods.effective);

    if (e.evtype >= x11::xi_touch_begin) {
        last_time_ = e.time;
        auto f = std::find_if(fingers_.begin(), fingers_.end(),
                              [&](const Finger &k) { return k.touch == e.detail && k.window == w->id; });
        if (f == fingers_.end()) {
            if (e.evtype != x11::xi_touch_begin) return;
            f = fingers_.insert(fingers_.end(), {e.detail, next_pointer_++, w->id});
        }
        Event out = event(*w, e.evtype == x11::xi_touch_begin ? EventType::pointer_down
                              : e.evtype == x11::xi_touch_end ? EventType::pointer_up
                                                              : EventType::pointer_move, e.time);
        out.pos = pos;
        out.pointer = f->pointer;
        out.kind = PointerKind::touch;
        out.mods = modifiers(state);
        out.pressure = e.evtype == x11::xi_touch_end ? 0.0f : 1.0f;
        if (e.evtype != x11::xi_touch_update) out.button = PointerButton::left;
        events_.push_back(out);
        if (e.evtype == x11::xi_touch_end) fingers_.erase(f);
        return;
    }

    auto device = [&] {
        return std::find_if(devices_.begin(), devices_.end(), [&](const Device &d) { return d.id == e.sourceid; });
    };
    auto d = device();
    if (d == devices_.end()) {    // it was plugged in
        read_devices();
        d = device();
        if (d == devices_.end()) return;
    }
    // The axes that changed.
    basic::Vec2 scrolled{0.0f, 0.0f};
    const double *value = e.valuators.values;
    for (int i = 0; i < e.valuators.length * 8; ++i) {
        if (!(e.valuators.bits[i / 8] >> i % 8 & 1)) continue;
        const double v = *value++;
        if (i == d->pressure) d->pressed = v;
        if (i == d->up.number) {
            scrolled.y = -static_cast<float>((v - d->up.last) / d->up.increment);
            d->up.last = v;
        }
        if (i == d->side.number) {
            scrolled.x = static_cast<float>((v - d->side.last) / d->side.increment);
            d->side.last = v;
        }
    }

    if (d->pressure >= 0) {
        last_time_ = e.time;
        pen_last_ = true;
        if (d->pointer == 0) d->pointer = next_pointer_++;
        const bool moved = e.evtype == x11::xi_motion;
        if (!moved && e.detail != 1 && e.detail != 3 && e.detail != 2) return;
        Event out = event(*w, moved                               ? EventType::pointer_move
                              : e.evtype == x11::xi_button_press ? EventType::pointer_down
                                                                  : EventType::pointer_up, e.time);
        out.pos = pos;
        out.pointer = d->pointer;
        out.kind = PointerKind::pen;
        out.mods = modifiers(state);
        out.pressure = static_cast<float>(std::clamp((d->pressed - d->least) / (d->most - d->least), 0.0, 1.0));
        if (!moved)
            out.button = e.detail == 1 ? PointerButton::left : e.detail == 2 ? PointerButton::middle : PointerButton::right;
        events_.push_back(out);
        if (!moved && e.detail == 1) d->down = e.evtype == x11::xi_button_press;
        if (w->away && w->buttons == 0 && !pen_down()) leave(*w, e.time);
        return;
    }
    if (e.evtype == x11::xi_motion) {
        if (e.flags & x11::pointer_emulated) return;    // a finger's, which came already
        if (scrolled.x != 0.0f || scrolled.y != 0.0f) {
            const bool whole = scrolled.x == std::round(scrolled.x) && scrolled.y == std::round(scrolled.y);
            wheel(*w, scrolled, pos, state, e.time, !whole);
        }
        pen_last_ = false;
        mouse(*w, EventType::pointer_move, PointerButton::none, pos, state, e.time);
        return;
    }
    // (A wheel's notches come as buttons too, for programs that know no axes.)
    const bool notch = e.detail >= 4 && e.detail <= 7;
    if ((e.flags & x11::pointer_emulated) && (!notch || d->up.number >= 0 || d->side.number >= 0)) return;
    button(*w, e.evtype == x11::xi_button_press, static_cast<unsigned>(e.detail), pos, state, e.time);
}

// ---- keys and text ----

char32_t X11::character(x11::KeySym s) const {
    if (x.xkbcommon) return x.xkb_keysym_to_utf32(static_cast<std::uint32_t>(s));
    if ((s >= 0x20 && s <= 0x7E) || (s >= 0xA0 && s <= 0xFF)) return static_cast<char32_t>(s);
    if (s >= 0x01000100 && s <= 0x0110FFFF) return static_cast<char32_t>(s - 0x01000000);
    return 0;
}

void X11::key(Win &w, bool down, x11::InputEvent &e, bool filtered) {
    if (e.time) last_time_ = e.time;
    const unsigned code = e.detail;
    auto held = std::find(held_.begin(), held_.end(), code);
    // A key that an input method used: only what it makes of it counts. (Code 0 is its text.)
    if (code != 0 && (down ? !filtered : held != held_.end() || !filtered)) {
        Event out = event(w, down ? EventType::key_down : EventType::key_up, e.time);
        out.key = key_of(code);
        const int group = static_cast<int>(e.state >> 13 & 3);
        x11::KeySym plain = x.XkbKeycodeToKeysym(display_, static_cast<unsigned char>(code), group, 0);
        if (char32_t c = character(plain); c >= 0x20 && c != 0x7F) out.codepoint = c;
        out.mods = modifiers(e.state);
        const std::uint16_t own = modifier_of(out.key);
        out.mods = static_cast<std::uint16_t>(down ? out.mods | own : out.mods & ~own);
        out.repeat = down && held != held_.end();
        events_.push_back(out);
    }
    if (!down) {
        if (held != held_.end()) held_.erase(held);
        return;
    }
    if (filtered) return;
    if (code != 0 && held == held_.end()) held_.push_back(code);
    if (!w.text_input) return;

    x11::KeySym symbol = 0;
    std::string text;
    if (w.context) {
        int status = 0;
        text.resize(64);
        int n = x.Xutf8LookupString(w.context, &e, text.data(), static_cast<int>(text.size()), &symbol, &status);
        if (status == -1) {    // it is longer
            text.resize(static_cast<std::size_t>(n));
            n = x.Xutf8LookupString(w.context, &e, text.data(), n, &symbol, &status);
        }
        text.resize(status == 2 || status == 4 ? static_cast<std::size_t>(std::max(n, 0)) : 0);
    } else {
        char latin[32];
        x.XLookupString(&e, latin, sizeof latin, &symbol, nullptr);
        if (char32_t c = character(symbol)) add_utf8(text, c);
    }
    // Enter, Backspace, Ctrl+A and so on are keys, not text.
    if (text.empty() || static_cast<unsigned char>(text[0]) < 0x20 || text[0] == 0x7F) return;
    if (code != 0 && (e.state & (x11::control_mask | x11::alt_mask | x11::super_mask))) return;
    if (w.composing) {
        w.composed.clear();
        w.marks.clear();
        w.composed_caret = 0;
        tell_composition(w);
    }
    Event out = event(w, EventType::text, e.time);
    out.text = std::move(text);
    events_.push_back(out);
}

void X11::open_input_method() {
    if (method_ || method_tried_) return;
    method_tried_ = true;
    // Input methods go by the program's locale, which is "C" until somebody sets it to the user's.
    const char *locale = std::setlocale(LC_CTYPE, nullptr);
    if (!locale || std::strcmp(locale, "C") == 0) std::setlocale(LC_CTYPE, "");
    // The user's, or X's own, which knows accents and the compose key.
    for (const char *which : {"", "@im=none"}) {
        x.XSetLocaleModifiers(which);
        if ((method_ = x.XOpenIM(display_, nullptr, nullptr, nullptr))) break;
    }
    if (!method_) return;
    static constexpr auto gone = [](x11::InputContext *, x11::Pointer data, x11::Pointer) {
        // Its program ended, and the contexts with it. The next text field looks for another.
        auto *self = reinterpret_cast<X11 *>(data);
        self->method_ = nullptr;
        self->method_tried_ = false;
        for (auto &w : self->windows_) {
            w->context = nullptr;
            w->composed.clear();
            w->marks.clear();
            if (w->composing) self->tell_composition(*w);
        }
    };
    x11::Callback destroyed{reinterpret_cast<x11::Pointer>(this), gone};
    x.XSetIMValues(method_, "destroyCallback", &destroyed, nullptr);
    x11::Styles *styles = nullptr;
    method_composes_ = false;
    if (!x.XGetIMValues(method_, "queryInputStyle", &styles, nullptr) && styles) {
        for (int i = 0; i < styles->count; ++i)
            if (styles->styles[i] == (x11::preedit_callbacks | x11::status_nothing)) method_composes_ = true;
        x.XFree(styles);
    }
}

void X11::make_context(Win &w) {
    if (w.context || w.text_kind == TextInputKind::password) return;    // (a password is typed without one)
    open_input_method();
    if (!method_) return;
    static constexpr auto start = [](x11::InputContext *, x11::Pointer, x11::Pointer) { return -1; };    // any length
    static constexpr auto window = [](x11::Pointer data) { return reinterpret_cast<Win *>(data); };
    static constexpr auto done = [](x11::InputContext *, x11::Pointer data, x11::Pointer) {
        Win &n = *window(data);
        n.composed.clear();
        n.marks.clear();
        n.composed_caret = 0;
        if (n.composing) n.system->tell_composition(n);
    };
    static constexpr auto draw = [](x11::InputContext *, x11::Pointer data, x11::Pointer what) {
        Win &n = *window(data);
        const auto &d = *reinterpret_cast<const x11::PreeditDraw *>(what);
        const std::size_t first = std::min(n.composed.size(), static_cast<std::size_t>(std::max(d.first, 0)));
        const std::size_t length = std::min(n.composed.size() - first, static_cast<std::size_t>(std::max(d.length, 0)));
        const auto from = static_cast<std::ptrdiff_t>(first), to = static_cast<std::ptrdiff_t>(first + length);
        std::u32string text;
        if (d.text && d.text->string.multi_byte) {
            if (d.text->wide) {
                for (std::size_t i = 0; i < d.text->length; ++i) text += static_cast<char32_t>(d.text->string.wide_char[i]);
            } else {
                std::mbstate_t state{};
                const char *p = d.text->string.multi_byte;
                for (std::size_t i = 0; i < d.text->length; ++i) {
                    wchar_t c = 0;
                    std::size_t used = std::mbrtowc(&c, p, MB_CUR_MAX, &state);
                    if (used == 0 || used > MB_CUR_MAX) break;
                    text += static_cast<char32_t>(c);
                    p += used;
                }
            }
        }
        if (!d.text || !text.empty()) {
            n.composed.replace(first, length, text);
            n.marks.erase(n.marks.begin() + from, n.marks.begin() + to);
            n.marks.insert(n.marks.begin() + from, text.size(), 0ul);
        }
        // (With no text it may still be shown another way.)
        if (d.text && d.text->feedback)
            for (std::size_t i = 0; i < d.text->length && first + i < n.marks.size(); ++i)
                n.marks[first + i] = d.text->feedback[i];
        n.composed_caret = d.caret;
        n.system->tell_composition(n);
    };
    static constexpr auto caret = [](x11::InputContext *, x11::Pointer data, x11::Pointer what) {
        Win &n = *window(data);
        auto &c = *reinterpret_cast<x11::PreeditCaret *>(what);
        if (c.direction == 10) {    // to a position; else the method asks where it is
            n.composed_caret = c.position;
            n.system->tell_composition(n);
        }
        c.position = n.composed_caret;
    };
    const auto data = reinterpret_cast<x11::Pointer>(&w);
    if (method_composes_) {
        x11::StartCallback on_start{data, start};
        x11::Callback on_done{data, done}, on_draw{data, draw}, on_caret{data, caret};
        void *list = x.XVaCreateNestedList(0, "preeditStartCallback", &on_start, "preeditDoneCallback", &on_done,
                                           "preeditDrawCallback", &on_draw, "preeditCaretCallback", &on_caret, nullptr);
        w.context = x.XCreateIC(method_, "inputStyle", x11::preedit_callbacks | x11::status_nothing, "clientWindow",
                                w.xid, "focusWindow", w.xid, "preeditAttributes", list, nullptr);
        x.XFree(list);
    }
    for (unsigned long style : {x11::preedit_nothing | x11::status_nothing, x11::preedit_none | x11::status_none})
        if (!w.context)
            w.context = x.XCreateIC(method_, "inputStyle", style, "clientWindow", w.xid, "focusWindow", w.xid, nullptr);
    if (!w.context) return;
    // What the method needs to hear of.
    long more = 0;
    if (!x.XGetICValues(w.context, "filterEvents", &more, nullptr) && more) {
        long mine = x11::key_press_mask | x11::key_release_mask | x11::enter_mask | x11::leave_mask |
                    x11::exposure_mask | x11::structure_mask | x11::focus_mask | x11::property_mask;
        if (!xinput_) mine |= x11::button_press_mask | x11::button_release_mask | x11::motion_mask;
        x.XSelectInput(display_, w.xid, mine | more);
    }
}

void X11::end_context(Win &w) {
    if (w.context) x.XDestroyIC(w.context);
    w.context = nullptr;
}

void X11::tell_composition(Win &w) {
    Event e = event(w, EventType::composition);
    for (char32_t c : w.composed) add_utf8(e.text, c);
    // The part being converted, if there is one.
    auto target = [](unsigned long m) { return (m & (x11::reverse | x11::highlight)) != 0; };
    auto from = std::find_if(w.marks.begin(), w.marks.end(), target);
    auto to = std::find_if_not(from, w.marks.end(), target);
    if (from != to) {
        e.cursor = static_cast<std::int32_t>(from - w.marks.begin());
        e.selection_length = static_cast<std::int32_t>(to - from);
    } else {
        e.cursor = std::clamp(w.composed_caret, 0, static_cast<int>(w.composed.size()));
    }
    w.composing = !w.composed.empty();
    events_.push_back(e);
}

/* The candidates go under the line of text. */
void X11::place_input_method(Win &w) {
    if (!w.context) return;
    x11::Point at{static_cast<short>(pixels(w.caret.x)), static_cast<short>(pixels(w.caret.y + w.caret.h))};
    void *list = x.XVaCreateNestedList(0, "spotLocation", &at, nullptr);
    x.XSetICValues(w.context, "preeditAttributes", list, nullptr);
    x.XFree(list);
}

void X11::start_text_input(WindowId window, TextInputKind kind, basic::Rect caret) {
    Win *w = find(window);
    if (!w) return;
    w->caret = caret;
    if (!w->text_input || w->text_kind != kind) {
        stop_text_input(window);
        w->text_input = true;
        w->text_kind = kind;
        make_context(*w);
        if (w->context && w->focused && kind != TextInputKind::password) x.XSetICFocus(w->context);
    }
    place_input_method(*w);
}

void X11::stop_text_input(WindowId window) {
    Win *w = find(window);
    if (!w || !w->text_input) return;
    w->text_input = false;
    if (w->context) {
        if (char *rest = x.Xutf8ResetIC(w->context)) x.XFree(rest);
        x.XUnsetICFocus(w->context);
        // (A password must not go to it.)
        end_context(*w);
    }
    w->composed.clear();
    w->marks.clear();
    w->composed_caret = 0;
    w->composing = false;
}

void X11::set_cursor(WindowId window, Cursor cursor) {
    Win *w = find(window);
    if (!w || w->cursor == cursor) return;
    w->cursor = cursor;
    auto known = std::find_if(cursors_.begin(), cursors_.end(), [cursor](const auto &c) { return c.first == cursor; });
    if (known == cursors_.end()) {
        Id made = 0;
        if (cursor == Cursor::hidden) {
            const char none = 0;
            x11::Color black;
            Id bits = x.XCreateBitmapFromData(display_, root_, &none, 1, 1);
            made = x.XCreatePixmapCursor(display_, bits, bits, &black, &black, 0, 0);
            x.XFreePixmap(display_, bits);
        } else {
            auto [name, shape] = system_cursor(cursor);
            if (x.cursor) made = x.XcursorLibraryLoadCursor(display_, name);
            if (!made) made = x.XCreateFontCursor(display_, shape);
        }
        known = cursors_.insert(cursors_.end(), {cursor, made});
    }
    x.XDefineCursor(display_, w->xid, known->second);
    x.XFlush(display_);
}

// ---- the clipboard, links, files ----

/* On X the program whose text it is gives it to each that asks, as long as it runs. */
void X11::set_clipboard_text(std::string_view text) {
    own_clipboard(std::string(text), false);
}

bool X11::set_clipboard_image(const ClipboardImage &image) {
    own_clipboard(std::string(image.png), true);
    return owns_;
}

void X11::own_clipboard(std::string what, bool image) {
    const Id clipboard = atom(x11::clipboard_name);
    clipboard_ = std::move(what);
    has_image_ = image;
    x.XSetSelectionOwner(display_, clipboard, helper_, last_time_);
    owns_ = x.XGetSelectionOwner(display_, clipboard) == helper_;
}

void X11::give_clipboard(const x11::SelectionRequestEvent &e) {
    const Id property = e.property ? e.property : e.target;
    const Id targets = atom("TARGETS"), png = atom("image/png");
    const Id texts[] = {atom("UTF8_STRING"), atom("text/plain;charset=utf-8"), atom("text/plain")};
    long most = x.XExtendedMaxRequestSize(display_);
    if (most == 0) most = x.XMaxRequestSize(display_);
    XEvent answer;
    answer.selection.type = x11::selection_notify;
    answer.selection.window = e.requestor;
    answer.selection.selection = e.selection;
    answer.selection.target = e.target;
    answer.selection.time = e.time;
    const bool known = has_image_ ? e.target == png : std::find(std::begin(texts), std::end(texts), e.target) != std::end(texts);
    if (owns_ && has_image_ && e.target == targets) {
        set_property(e.requestor, property, 4, {targets, png});
        answer.selection.property = property;
    } else if (owns_ && e.target == targets) {
        set_property(e.requestor, property, 4, {targets, texts[0], texts[1], texts[2]});
        answer.selection.property = property;
    } else if (owns_ && known && clipboard_.size() / 4 + 100 < static_cast<std::size_t>(most)) {
        x.XChangeProperty(display_, e.requestor, property, e.target, 8, 0,
                          reinterpret_cast<const unsigned char *>(clipboard_.data()), static_cast<int>(clipboard_.size()));
        answer.selection.property = property;
    }
    x.XSendEvent(display_, e.requestor, 0, 0, &answer);
    x.XFlush(display_);
}

void X11::request_clipboard_text(WindowId window) {
    if (!find(window)) return;
    const Id clipboard = atom(x11::clipboard_name);
    const bool waiting = !asking_.empty();
    asking_.push_back(window);
    const Id owner = x.XGetSelectionOwner(display_, clipboard);
    if (owns_ && owner == helper_) return clipboard_came(has_image_ ? std::string() : clipboard_);
    if (!owner) return clipboard_came({});
    if (waiting && in_parts_ && now() - part_came_ < 2.0) return;    // it is on its way
    in_parts_ = false;    // (or its program is gone)
    parts_.clear();
    x.XConvertSelection(display_, clipboard, atom("UTF8_STRING"), atom("FINLET_CLIPBOARD"), helper_, last_time_);
    x.XFlush(display_);
}

/* As text, but in one kind only: programs that have a picture have it as a PNG file. */
bool X11::request_clipboard_image(WindowId window) {
    if (!find(window)) return false;
    const Id clipboard = atom(x11::clipboard_name), into = atom("FINLET_PICTURE");
    image_for_ = window;
    image_asked_ = true;
    image_in_parts_ = false;
    image_parts_.clear();
    const Id owner = x.XGetSelectionOwner(display_, clipboard);
    if (!owner || (owns_ && owner == helper_)) {
        image_came(owner && has_image_ ? clipboard_ : std::string());
        return true;
    }
    x.XDeleteProperty(display_, helper_, into);
    x.XConvertSelection(display_, clipboard, atom("image/png"), into, helper_, last_time_);
    x.XFlush(display_);
    return true;
}

void X11::image_came(std::string file) {
    image_in_parts_ = false;
    const Win *w = find(image_for_);
    if (!std::exchange(image_asked_, false) || !w) return;
    Event e = event(*w, EventType::clipboard_image);
    e.text = std::move(file);
    events_.push_back(std::move(e));
}

void X11::take_clipboard(const x11::SelectionEvent &e) {
    if (e.window == helper_ && e.target == atom("image/png")) {
        const Id image = atom("FINLET_PICTURE");
        if (!image_asked_ || e.property == 0) return image_came({});
        Id kind = 0;
        std::string file = bytes(helper_, image, false, &kind);
        image_in_parts_ = kind == atom("INCR");
        x.XDeleteProperty(display_, helper_, image);    // (the first part, please)
        x.XFlush(display_);
        if (!image_in_parts_) image_came(std::move(file));
        return;
    }
    if (e.window != helper_ || asking_.empty()) return;
    const Id into = atom("FINLET_CLIPBOARD"), latin = 31;    // STRING
    if (e.property == 0) {
        if (e.target == latin) return clipboard_came({});
        x.XConvertSelection(display_, atom(x11::clipboard_name), latin, into, helper_, last_time_);    // an old program's
        x.XFlush(display_);
        return;
    }
    Id type = 0;
    std::string text = bytes(helper_, into, false, &type);
    if (type == atom("INCR")) {
        in_parts_ = true;
        part_came_ = now();
        parts_.clear();
        x.XDeleteProperty(display_, helper_, into);    // the first part, please
        x.XFlush(display_);
        return;
    }
    x.XDeleteProperty(display_, helper_, into);
    if (type == latin) {
        std::string wide;
        for (char c : text) add_utf8(wide, static_cast<unsigned char>(c));
        text = std::move(wide);
    }
    clipboard_came(std::move(text));
}

void X11::clipboard_came(std::string text) {
    std::erase(text, '\r');
    for (WindowId id : std::exchange(asking_, {}))
        if (Win *w = find(id)) {
            Event e = event(*w, EventType::clipboard_text);
            e.text = text;
            events_.push_back(std::move(e));
        }
}

// ---- files dragged over a window ----

void X11::files(Win &w, EventType type, std::string paths) {
    Event e = event(w, type);
    e.pos = drag_.pos;
    e.text = std::move(paths);
    events_.push_back(std::move(e));
}

/* An answer to the program that drags. */
void X11::tell_source(const char *what, long a, long b, long c) {
    const Win *w = find(drag_.window);
    XEvent e;
    e.message.type = x11::client_message;
    e.message.window = drag_.source;
    e.message.message_type = atom(what);
    e.message.format = 32;
    e.message.data[0] = w ? static_cast<long>(w->xid) : 0;
    e.message.data[1] = a;
    e.message.data[2] = b;
    e.message.data[3] = 0;
    e.message.data[4] = c;
    x.XSendEvent(display_, drag_.source, 0, 0, &e);
    x.XFlush(display_);
}

void X11::drag_message(Win &w, const x11::ClientMessageEvent &e) {
    const auto source = static_cast<Id>(e.data[0]);
    const Id list = atom("text/uri-list"), copy = atom("XdndActionCopy");
    if (e.message_type == atom("XdndEnter")) {
        drag_ = {};
        drag_.source = source;
        drag_.window = w.id;
        if (e.data[1] & 1) {    // more kinds than fit into the message
            const Vector<unsigned long> all = values(source, atom("XdndTypeList"));
            drag_.files = std::find(all.begin(), all.end(), list) != all.end();
        } else {
            drag_.files = std::find(e.data + 2, e.data + 5, static_cast<long>(list)) != e.data + 5;
        }
        return;
    }
    if (drag_.source == 0 || source != drag_.source || w.id != drag_.window) return;
    if (e.message_type == atom("XdndPosition")) {
        int px = static_cast<int>(e.data[2] >> 16 & 0xFFFF), py = static_cast<int>(e.data[2] & 0xFFFF);
        Id child = 0;
        x.XTranslateCoordinates(display_, root_, w.xid, px, py, &px, &py, &child);
        drag_.pos = logical(px, py);
        if (drag_.files) files(w, EventType::files_over);
        tell_source("XdndStatus", drag_.files ? 3 : 0, 0, drag_.files ? static_cast<long>(copy) : 0);
    } else if (e.message_type == atom("XdndLeave")) {
        if (drag_.files) files(w, EventType::files_leave);
        drag_ = {};
    } else if (e.message_type == atom("XdndDrop")) {
        if (drag_.files) {
            x.XConvertSelection(display_, atom("XdndSelection"), list, atom("FINLET_DROP"), helper_,
                                static_cast<x11::Time>(e.data[2]));
            x.XFlush(display_);
        } else {
            tell_source("XdndFinished", 0, 0, 0);
            drag_ = {};
        }
    }
}

/* The path of a file:// link, or nothing. */
std::string path_of(std::string_view link) {
    if (!link.starts_with("file://")) return {};
    link.remove_prefix(7);
    const std::size_t slash = link.find('/');    // (after the name of this computer, if it is there)
    if (slash == link.npos) return {};
    link.remove_prefix(slash);
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
    std::string out;
    for (std::size_t i = 0; i < link.size(); ++i) {
        if (link[i] == '%' && i + 2 < link.size() && digit(link[i + 1]) >= 0 && digit(link[i + 2]) >= 0) {
            out += static_cast<char>(digit(link[i + 1]) * 16 + digit(link[i + 2]));
            i += 2;
        } else {
            out += link[i];
        }
    }
    return out.find('\n') == out.npos && out.find('\0') == out.npos ? out : std::string();
}

/* What was dropped came: a link on each line. */
void X11::dropped(const x11::SelectionEvent &e) {
    std::string links;
    if (e.property) {
        links = bytes(helper_, e.property, false);
        x.XDeleteProperty(display_, helper_, e.property);
    }
    if (drag_.source == 0) return;
    std::string paths;
    for (std::string_view rest = links; !rest.empty();) {
        const std::size_t end = std::min(rest.find_first_of("\r\n"), rest.size());
        if (std::string path = path_of(rest.substr(0, end)); !path.empty()) paths += (paths.empty() ? "" : "\n") + path;
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    const bool any = !paths.empty();
    if (Win *w = find(drag_.window)) files(*w, any ? EventType::files_drop : EventType::files_leave, std::move(paths));
    tell_source("XdndFinished", any ? 1 : 0, any ? static_cast<long>(atom("XdndActionCopy")) : 0, 0);
    drag_ = {};
}

bool X11::open_url(std::string_view url) {
    if (!is_link(url) || !on_path("xdg-open")) return false;
    return start({"xdg-open", std::string(url)}, -1, true) > 0;
}

/* What such a program answers; none if the user gave up. Until then the windows take no input, but
   the system sees that the program lives. */
std::optional<std::string> X11::answer_of(const Vector<std::string> &command) {
    int out[2];
    if (pipe(out) != 0) return std::nullopt;
    for (int f : out) fcntl(f, F_SETFD, FD_CLOEXEC);
    const pid_t child = start(command, out[1], false);
    close(out[1]);
    std::string answer;
    for (bool open = child > 0; open;) {
        pollfd files[] = {{out[0], POLLIN, 0}, {x.XConnectionNumber(display_), POLLIN, 0}};
        if (x.XPending(display_) == 0) ::poll(files, 2, -1);
        else ::poll(files, 1, 0);
        while (x.XPending(display_) > 0) {
            XEvent e;
            x.XNextEvent(display_, &e);
            const std::size_t had = events_.size();
            handle(e);
            for (std::size_t i = had; i < events_.size();) {
                const EventType t = events_[i].type;
                const bool input = t == EventType::pointer_down || t == EventType::key_down || t == EventType::text ||
                                   t == EventType::wheel || t == EventType::window_close;
                if (input) events_.erase(events_.begin() + static_cast<std::ptrdiff_t>(i));
                else ++i;
            }
        }
        if (files[0].revents == 0) continue;
        char some[512];
        const ssize_t n = read(out[0], some, sizeof some);
        if (n > 0) answer.append(some, static_cast<std::size_t>(n));
        else open = n < 0 && errno == EINTR;
    }
    close(out[0]);
    int status = 0;
    if (child > 0)
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    while (!answer.empty() && answer.back() == '\n') answer.pop_back();
    if (child <= 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) return std::nullopt;
    return answer;
}

/* The desktop's own dialog, by the program that shows it: GNOME's zenity or KDE's kdialog. */
Vector<std::string> X11::ask_files(const FileDialog &dialog) {
    using Ask = FileDialog::Ask;
    const bool save = dialog.ask == Ask::save, folder = dialog.ask == Ask::folder, several = dialog.ask == Ask::open_several;
    const char *desktop = std::getenv("XDG_CURRENT_DESKTOP");
    bool kde = desktop && std::string_view(desktop).find("KDE") != std::string_view::npos;
    if (!on_path(kde ? "kdialog" : "zenity")) kde = !kde;
    if (!on_path(kde ? "kdialog" : "zenity")) return {};
    std::string filters, name(dialog.folder);
    if (!name.empty() && name.back() != '/') name += '/';    // (or zenity takes it for a file)
    if (save) name += dialog.file_name;
    auto spaced = [](std::string_view patterns) {
        std::string s(patterns);
        std::replace(s.begin(), s.end(), ';', ' ');
        return s;
    };
    for (;;) {
        Vector<std::string> command;
        if (kde) {
            filters.clear();
            for (const FileFilter &f : dialog.filters)
                filters += (filters.empty() ? "" : "\n") + std::string(f.name) + " (" + spaced(f.patterns) + ")";
            command = {"kdialog", save ? "--getsavefilename" : folder ? "--getexistingdirectory" : "--getopenfilename",
                       name.empty() ? "." : name};
            if (!filters.empty() && !folder) command.push_back(filters);
            if (several) command.insert(command.end(), {"--multiple", "--separate-output"});
            if (!dialog.title.empty()) command.insert(command.begin() + 1, {"--title", std::string(dialog.title)});
        } else {
            command = {"zenity", "--file-selection"};
            // (zenity 3 replaces a file without asking otherwise; 4 always asks.)
            if (folder) command.push_back("--directory");
            if (several) command.insert(command.end(), {"--multiple", "--separator=\n"});
            if (save) command.insert(command.end(), {"--save", "--confirm-overwrite"});
            if (!dialog.title.empty()) command.push_back("--title=" + std::string(dialog.title));
            if (!name.empty()) command.push_back("--filename=" + name);
            if (!folder)
                for (const FileFilter &f : dialog.filters)
                    command.push_back("--file-filter=" + std::string(f.name) + " | " + spaced(f.patterns));
        }
        std::optional<std::string> answer = answer_of(command);
        if (!answer || answer->empty()) return {};
        if (several) {
            Vector<std::string> all;
            for (std::size_t at = 0; at < answer->size();) {
                const std::size_t end = std::min(answer->find('\n', at), answer->size());
                if (end > at) all.push_back(answer->substr(at, end - at));
                at = end + 1;
            }
            return all;
        }
        const std::size_t slash = answer->rfind('/');
        if (!save || dialog.extension.empty() ||
            answer->find('.', slash == std::string::npos ? 0 : slash) != std::string::npos)
            return {*answer};
        *answer += "." + std::string(dialog.extension);
        if (access(answer->c_str(), F_OK) != 0) return {*answer};
        // The dialog did not know this name, so nobody has asked yet.
        const std::string ask = "\"" + answer->substr(answer->rfind('/') + 1) + "\" exists already. Replace it?";
        if (kde) command = {"kdialog", "--warningyesno", ask};
        else command = {"zenity", "--question", "--no-markup", "--text=" + ask};
        if (answer_of(command)) return {*answer};
        name = std::move(*answer);
    }
}

// ---- fonts ----

/* fontconfig, which knows the system's fonts and the user's choice among them. */
struct Fontconfig {
    struct Config;
    struct Pattern;
#define FINLET_FONTCONFIG(X)                                                   \
    X(Config *, FcInitLoadConfigAndFonts, ())                                  \
    X(void, FcConfigDestroy, (Config *))                                       \
    X(Pattern *, FcNameParse, (const unsigned char *))                         \
    X(int, FcConfigSubstitute, (Config *, Pattern *, int))                     \
    X(Pattern *, FcFontMatch, (Config *, Pattern *, int *))                    \
    X(int, FcPatternGetString, (const Pattern *, const char *, int, unsigned char **)) \
    X(int, FcPatternGetInteger, (const Pattern *, const char *, int, int *))   \
    X(void, FcPatternDestroy, (Pattern *))
#define X(result, name, parameters) result(*name) parameters = nullptr;
    FINLET_FONTCONFIG(X)
#undef X
    Config *config = nullptr;

    Fontconfig() {
        void *library = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
        bool all = true;
#define X(result, name, parameters)                                       \
    name = reinterpret_cast<result(*) parameters>(dlsym(library, #name)); \
    all = all && name;
        FINLET_FONTCONFIG(X)
#undef X
        if (all) config = FcInitLoadConfigAndFonts();
    }
    ~Fontconfig() {
        if (config) FcConfigDestroy(config);
    }
    Fontconfig(const Fontconfig &) = delete;
    Fontconfig &operator=(const Fontconfig &) = delete;

    /* The file of the font for a pattern, and its face there. */
    std::pair<std::string, int> find(const char *what) {
        std::pair<std::string, int> out;
        if (!config) return out;
        // (Said here, since FcDefaultSubstitute would load the configuration once more, and keep it.)
        const std::string pattern = std::string(what) + ":slant=0:weight=80:width=100";
        Pattern *p = FcNameParse(reinterpret_cast<const unsigned char *>(pattern.c_str()));
        if (!p) return out;
        FcConfigSubstitute(config, p, 0);
        int result = 0;
        if (Pattern *m = FcFontMatch(config, p, &result)) {
            unsigned char *file = nullptr;
            int face = 0;
            if (FcPatternGetString(m, "file", 0, &file) == 0 && file) out.first = reinterpret_cast<const char *>(file);
            // (Above 16 bits: an instance of a variable font.)
            if (FcPatternGetInteger(m, "index", 0, &face) == 0) out.second = face & 0xFFFF;
            FcPatternDestroy(m);
        }
        FcPatternDestroy(p);
        return out;
    }
};

Vector<std::uint8_t> read_font(const std::string &path) {
    Vector<std::uint8_t> out;
    int f = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (f < 0) return out;
    const off_t size = lseek(f, 0, SEEK_END);
    if (size > 0 && size < (off_t{1} << 30) && lseek(f, 0, SEEK_SET) == 0) {
        out.resize(static_cast<std::size_t>(size));
        std::size_t have = 0;
        while (have < out.size()) {
            const ssize_t n = read(f, out.data() + have, out.size() - have);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            have += static_cast<std::size_t>(n);
        }
        if (have != out.size()) out.clear();
    }
    close(f);
    return out;
}

/* The fonts for some patterns, each once. */
Vector<SystemFont> fonts_for(std::span<const char *const> patterns, const char *otherwise) {
    Vector<SystemFont> out;
    Vector<std::pair<std::string, int>> known;
    Fontconfig config;
    for (const char *p : patterns) {
        std::pair<std::string, int> f = config.find(p);
        if (f.first.empty() || std::find(known.begin(), known.end(), f) != known.end()) continue;
        known.push_back(f);
        if (Vector<std::uint8_t> file = read_font(f.first); !file.empty()) out.push_back({std::move(file), f.second});
    }
    if (out.empty())
        if (Vector<std::uint8_t> file = read_font(otherwise); !file.empty()) out.push_back({std::move(file), 0});
    return out;
}

}  // namespace

std::unique_ptr<WindowSystem> make_window_system() {
    auto system = std::make_unique<X11>();
    if (!system->usable()) return nullptr;
    return system;
}

Vector<SystemFont> system_ui_fonts() {
    // Han characters look as the user's language writes them.
    std::string_view language;
    for (const char *name : {"LC_ALL", "LC_CTYPE", "LANG"})
        if (const char *v = std::getenv(name); v && *v && language.empty()) language = v;
    const char *ja = "sans-serif:lang=ja", *zh = "sans-serif:lang=zh-cn", *ko = "sans-serif:lang=ko";
    Vector<const char *> patterns{"sans-serif:lang=en"};
    if (language.starts_with("zh")) patterns.insert(patterns.end(), {zh, ja, ko});
    else if (language.starts_with("ko")) patterns.insert(patterns.end(), {ko, ja, zh});
    else patterns.insert(patterns.end(), {ja, zh, ko});
    patterns.push_back("sans-serif:charset=2713 25b6 2192");    // symbols
    return fonts_for(patterns, "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
}

GlyphSource *system_glyphs() { return nullptr; }
std::optional<SystemFont> system_monospace_font() {
    constexpr const char *pattern[] = {"monospace:lang=en"};
    Vector<SystemFont> found = fonts_for(pattern, "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf");
    if (found.empty()) return std::nullopt;
    return std::move(found.front());
}

}  // namespace finlet
