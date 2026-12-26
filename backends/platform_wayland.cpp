// The windowing library on Wayland itself.
//
// A compositor tells nobody where windows are, so they cannot be placed; popups go by their parent.
// Where it draws no title bars (GNOME, Weston) the ones here are drawn, on surfaces of their own
// around the window's, so that a renderer sees only the contents.
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

#include "finlet/text.hpp"
#include "platform_linux.hpp"
#include "wayland.hpp"

namespace finlet::desktop {

namespace {

namespace wl = wayland;
using wl::Argument;
using wl::Proxy;

constexpr int title_height = 32, border = 8, button_width = 42;    // of the frames drawn here, logical pixels
constexpr const char *text_kinds[] = {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "TEXT", "STRING"};
constexpr const char *png_kind = "image/png", *files_kind = "text/uri-list";

constexpr struct {
    const char *name;
    int mods;
} modifier_names[] = {{"Shift", mod_shift}, {"Control", mod_ctrl | mod_primary}, {"Mod1", mod_alt}, {"Mod4", mod_super}};

/* A cursor's name in a theme, and its number in the protocol cursor-shape. */
std::pair<const char *, std::uint32_t> system_cursor(Cursor c) noexcept {
    switch (c) {
    case Cursor::text: return {"text", 9};
    case Cursor::pointer: return {"pointer", 4};
    case Cursor::crosshair: return {"crosshair", 8};
    case Cursor::move: return {"all-scroll", 32};
    case Cursor::not_allowed: return {"not-allowed", 15};
    case Cursor::wait: return {"wait", 6};
    case Cursor::progress: return {"progress", 5};
    case Cursor::resize_ew: return {"ew-resize", 26};
    case Cursor::resize_ns: return {"ns-resize", 27};
    case Cursor::resize_nwse: return {"nwse-resize", 29};
    case Cursor::resize_nesw: return {"nesw-resize", 28};
    default: return {"default", 1};
    }
}

/* Text that a message can carry: they are at most 4096 bytes long. */
std::string short_text(std::string_view text) {
    if (text.size() > 1000) {
        std::size_t end = 1000;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
        text = text.substr(0, end);
    }
    return std::string(text);
}

std::int32_t characters(std::string_view text, std::int32_t bytes) {
    const auto end = std::min(text.size(), static_cast<std::size_t>(std::max(bytes, 0)));
    return static_cast<std::int32_t>(
        std::count_if(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(end),
                      [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

/* Writes to a pipe whose reader may be gone, which would otherwise end the program (SIGPIPE). */
ssize_t write_quietly(int file, const char *data, std::size_t size) {
    sigset_t pipe_only, before, pending;
    sigemptyset(&pipe_only);
    sigaddset(&pipe_only, SIGPIPE);
    sigpending(&pending);
    const bool was = sigismember(&pending, SIGPIPE) == 1;
    pthread_sigmask(SIG_BLOCK, &pipe_only, &before);
    const ssize_t n = write(file, data, size);
    const int error = errno;
    if (n < 0 && error == EPIPE && !was) {
        const timespec none{};
        while (sigtimedwait(&pipe_only, nullptr, &none) < 0 && errno == EINTR) {}
    }
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    errno = error;
    return n;
}

class Wayland final : public System {
public:
    Wayland();
    ~Wayland() override;
    bool usable() const noexcept { return usable_; }

    bool open(const WindowDesc &desc) override;
    bool wait(double seconds) override;
    basic::Vec2 window_size(WindowId window) const override;
    float window_scale(WindowId window) const override;
    Pixels framebuffer_size(WindowId window) const override;
    bool window_shown(WindowId window) const override;
    NativeWindow native(WindowId window) const override;

    PlatformCapabilities capabilities() const override { return {true, true, false}; }
    void request_clipboard_text(WindowId window) override;
    void set_clipboard_text(std::string_view text) override { own_clipboard(std::string(text), false); }
    bool request_clipboard_image(WindowId window) override;
    bool set_clipboard_image(const ClipboardImage &image) override {
        own_clipboard(std::string(image.png), true);
        return true;
    }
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

private:
    /* The surfaces of a window: the contents, and around them the frame drawn here. */
    enum Part { contents, title_bar, top_edge, left_edge, right_edge, bottom_edge, nowhere };
    enum Button { no_button, minimize_button, maximize_button, close_button };
    struct Piece {
        Proxy *surface = nullptr, *sub = nullptr, *viewport = nullptr;
    };
    struct Output {
        std::uint32_t name = 0;
        Proxy *proxy = nullptr;
        int scale = 1, width = 0, height = 0;    // pixels
        bool turned = false;
    };
    struct Win {
        WindowId id = 0, parent = 0;
        bool popup = false, resizable = true, decorated = true;
        std::string title;
        Proxy *surface = nullptr, *shell = nullptr, *role = nullptr;    // (role: a toplevel or a popup)
        Proxy *decoration = nullptr, *viewport = nullptr, *fractional = nullptr;
        Piece frame[nowhere];
        int width = 1, height = 1;              // of the contents, logical pixels
        int free_width = 1, free_height = 1;    // while it was neither maximised nor tiled
        int x = 0, y = 0;                       // a popup's place in its parent
        float scale = 1.0f;
        bool scale_told = false;                // by the compositor; else it goes by the outputs
        Vector<Proxy *> outputs;                // it is on
        bool configured = false;                // it may be drawn
        bool by_compositor = false;             // the frame is
        bool maximized = false, fullscreen = false, tiled = false, active = false, suspended = false;
        struct {
            int x = 0, y = 0, width = 0, height = 0;
            bool by_compositor = false, maximized = false, fullscreen = false, tiled = false, active = false;
            bool suspended = false;
        } next;                                 // what it is to become
        bool can_minimize = true, can_maximize = true;
        int bounds_width = 0, bounds_height = 0;
        Button hot = no_button;                 // under the mouse
        Cursor cursor = Cursor::arrow;
        bool inside = false;                    // the mouse is
        unsigned buttons = 0;                   // of the mouse, held: a bit each
        bool focused = false;
        bool text_input = false;
        TextInputKind text_kind = TextInputKind::text;
        basic::Rect caret;
        bool composing = false;
    };
    struct Place {
        Win *window = nullptr;
        Part part = nowhere;
    };
    /* The mouse or a pen, as something that has a cursor. */
    struct Pointing {
        Proxy *proxy = nullptr, *shape = nullptr, *image = nullptr;
        std::uint32_t serial = 0;       // of its coming to a window
        WindowId window = 0;
        Part part = nowhere;
        basic::Vec2 pos;
    };
    struct Pen : Pointing {
        std::uint64_t pointer = 0;      // Finlet's id, while it is near
        float pressure = 0.0f;
        bool down = false, came = false, moved = false, went = false;
        Vector<std::pair<PointerButton, bool>> pressed;    // in this frame
    };
    struct Finger {
        std::int32_t touch = 0;
        std::uint64_t pointer = 0;
        WindowId window = 0;
        basic::Vec2 pos;
    };
    struct Offer {
        Proxy *proxy = nullptr;
        Vector<std::string> kinds;
        std::uint32_t action = 0;
        bool has(std::string_view kind) const { return std::find(kinds.begin(), kinds.end(), kind) != kinds.end(); }
    };
    /* What comes from another program, and what goes to one, through a pipe. */
    struct Coming {
        int file = -1;
        EventType what = EventType::clipboard_text;
        WindowId window = 0;
        std::string data;
        Offer drop;                     // files_drop: to be told when they came
        basic::Vec2 pos;
    };
    struct Going {
        int file = -1;
        std::shared_ptr<const std::string> data;
        std::size_t at = 0;
    };
    struct Theme {
        int scale = 1;
        wl::CursorTheme *theme = nullptr;
    };

    // ---- objects ----

    template <auto handle>
    static int told(const void *self, void *object, std::uint32_t event, const wl::Message *, Argument *a) {
        (const_cast<Wayland *>(static_cast<const Wayland *>(self))->*handle)(static_cast<Proxy *>(object), event, a);
        return 0;
    }
    /* Has a member function called for the object's events, which is forgotten at the end at the latest. */
    template <auto handle>
    Proxy *listen(Proxy *object) {
        if (object) x.wl_proxy_add_dispatcher(object, told<handle>, this, nullptr);
        return keep(object);
    }
    Proxy *keep(Proxy *object) {
        if (object) objects_.push_back(object);
        return object;
    }
    void ignore(Proxy *, std::uint32_t, Argument *) {}
    /* Destroys it, by its request for that if it has one. */
    void drop(Proxy *&object, int request = -1) {
        if (!object) return;
        if (request >= 0) x.send(object, static_cast<std::uint32_t>(request));
        std::erase(objects_, object);
        x.wl_proxy_destroy(std::exchange(object, nullptr));
    }
    void release(Proxy *&object, std::uint32_t request, std::uint32_t since) {
        if (object) drop(object, x.wl_proxy_get_version(object) >= since ? static_cast<int>(request) : -1);
    }

    void registry_event(Proxy *, std::uint32_t event, Argument *a);
    void output_event(Proxy *output, std::uint32_t event, Argument *a);
    void wm_event(Proxy *wm, std::uint32_t event, Argument *a);
    void buffer_event(Proxy *buffer, std::uint32_t event, Argument *a);

    // ---- windows ----

    Win *find(WindowId id) noexcept;
    const Win *find(WindowId id) const noexcept { return const_cast<Wayland *>(this)->find(id); }
    template <class F>
    Win *find_if(F &&f) {
        auto it = std::find_if(windows_.begin(), windows_.end(), [&](const auto &w) { return f(*w); });
        return it == windows_.end() ? nullptr : it->get();
    }
    Place find_surface(const Proxy *surface) noexcept;
    WindowId make(const WindowDesc &desc, WindowId id);
    void remove(Win &w);
    Proxy *positioner(const Win &w, const Win &parent);
    void surface_event(Proxy *surface, std::uint32_t event, Argument *a);
    void fractional_event(Proxy *fractional, std::uint32_t event, Argument *a);
    void shell_event(Proxy *shell, std::uint32_t event, Argument *a);
    void toplevel_event(Proxy *toplevel, std::uint32_t event, Argument *a);
    void popup_event(Proxy *popup, std::uint32_t event, Argument *a);
    void decoration_event(Proxy *decoration, std::uint32_t event, Argument *a);
    void token_event(Proxy *token, std::uint32_t event, Argument *a);
    void become_next(Win &w);
    void resized(Win &w, int width, int height);
    void set_scale(Win &w, float scale);
    void scale_by_outputs(Win &w);
    void lose();

    Event event(const Win &w, EventType type, std::uint32_t time = 0) { return event_of(w.id, type, time); }

    // ---- frames ----

    bool framed(const Win &w) const noexcept {
        return !w.popup && w.decorated && !w.by_compositor && !w.fullscreen && subcompositor_ && shm_;
    }
    int above(const Win &w) const noexcept { return framed(w) ? title_height : 0; }
    void lay_out_frame(Win &w);
    void paint_title(Win &w);
    void paint_edge(Win &w, Part part);
    void draw_title(Win &w, Vector<std::uint32_t> &pixels, int width, int height, int left, int right);
    void show(Win &w, Part part, const Vector<std::uint32_t> &pixels, int width, int height, basic::Rect at);
    Button button_at(const Win &w, float x) const noexcept;
    Cursor cursor_at(const Win &w, Part part, basic::Vec2 pos) const noexcept;
    std::uint32_t edge_at(const Win &w, Part part, basic::Vec2 pos) const noexcept;
    void hover(Win &w, Button button);
    void press_frame(Win &w, Part part, basic::Vec2 pos, std::uint32_t serial, bool second);
    void push(Win &w, Button button);

    // ---- input ----

    void seat_event(Proxy *, std::uint32_t event, Argument *a);
    void pointer_event(Proxy *, std::uint32_t event, Argument *a);
    void keyboard_event(Proxy *, std::uint32_t event, Argument *a);
    void touch_event(Proxy *, std::uint32_t event, Argument *a);
    void text_event(Proxy *, std::uint32_t event, Argument *a);
    void tablets_event(Proxy *, std::uint32_t event, Argument *a);
    void tablet_event(Proxy *tablet, std::uint32_t event, Argument *a);
    void tool_event(Proxy *tool, std::uint32_t event, Argument *a);
    void pad_event(Proxy *pad, std::uint32_t event, Argument *a);
    void group_event(Proxy *group, std::uint32_t event, Argument *a);

    void mouse(Win &w, EventType type, PointerButton button, std::uint32_t time);
    void leave(Win &w, std::uint32_t time);
    void turn_wheel(std::uint32_t time);
    void pen_frame(Pen &pen, std::uint32_t time);
    void show_cursor(Pointing &p, bool tool);
    void focus(Win &w, bool in);

    void read_keymap(int file, std::uint32_t size);
    void key(Win &w, std::uint32_t code, bool down, bool repeat, std::uint32_t time);
    std::string text_of(std::uint32_t code);
    void repeat_key();
    void end_composition(Win &w);
    void ask_input_method(Win &w, bool enable);

    // ---- the clipboard, files ----

    void device_event(Proxy *, std::uint32_t event, Argument *a);
    void offer_event(Proxy *offer, std::uint32_t event, Argument *a);
    void source_event(Proxy *source, std::uint32_t event, Argument *a);
    void own_clipboard(std::string what, bool image);
    void receive(const Offer &offer, const char *kind, Coming coming);
    void came(Coming &c);
    void move_data();
    void drop_offer(Offer &offer) {
        drop(offer.proxy, wl::data_offer::destroy);
        offer = {};
    }
    Offer *find_offer(const Proxy *proxy);

    void take(bool all) override;
    void sleep(double seconds, int file) override;

    wl::Client x;
    wl::Display *display_ = nullptr;
    bool usable_ = false, lost_ = false;
    Vector<Proxy *> objects_;    // that were not destroyed yet
    Proxy *registry_ = nullptr, *compositor_ = nullptr, *subcompositor_ = nullptr, *shm_ = nullptr, *wm_ = nullptr;
    Proxy *viewporter_ = nullptr, *fractional_ = nullptr, *decorations_ = nullptr, *activation_ = nullptr;
    Proxy *shapes_ = nullptr, *text_inputs_ = nullptr, *tablets_ = nullptr, *data_manager_ = nullptr;
    Vector<Output> outputs_;
    Vector<std::unique_ptr<Win>> windows_;
    WindowId next_ = 1;
    Vector<std::pair<Proxy *, WindowId>> tokens_;    // asked for, to turn to a window

    std::unique_ptr<Fonts> fonts_;    // for the titles
    bool all_fonts_ = false;

    Proxy *seat_ = nullptr;
    std::uint32_t seat_name_ = 0;
    std::uint32_t serial_ = 0;        // of the user's last press
    Pointing mouse_;
    Button pushed_ = no_button;
    double pushed_at_ = -1.0;         // the title bar, when
    float wheel_[2] = {};             // of this frame: down, right; in pixels
    std::int32_t notches_[2] = {};    // and in 120ths of a notch
    bool wheel_moved_ = false, wheel_notched_ = false;
    Vector<Theme> themes_;

    Proxy *keyboard_ = nullptr;
    WindowId keys_to_ = 0;
    bool has_keys_ = false;
    wl::XkbContext *xkb_ = nullptr;
    wl::XkbKeymap *keymap_ = nullptr;
    wl::XkbState *keys_ = nullptr;
    wl::ComposeState *compose_ = nullptr;
    std::uint16_t mods_ = mod_none;
    int repeat_rate_ = 25, repeat_delay_ = 600;
    std::uint32_t repeating_ = 0;     // the key's code
    double repeat_at_ = 0.0;

    Proxy *touch_ = nullptr;
    Vector<Finger> fingers_;
    std::uint64_t next_pointer_ = 1;
    Proxy *tablet_seat_ = nullptr;
    Vector<std::unique_ptr<Pen>> pens_;

    Proxy *text_ = nullptr;
    WindowId text_to_ = 0;
    bool has_text_ = false;
    std::string next_text_, next_composition_;
    std::int32_t next_begin_ = 0, next_end_ = 0;

    Proxy *data_device_ = nullptr, *source_ = nullptr;
    std::shared_ptr<const std::string> clipboard_;    // ours: a text, or a PNG file
    bool owns_ = false, has_image_ = false;
    Vector<Offer> offers_;            // not known yet what for
    Offer selection_, drag_;
    WindowId drag_window_ = 0;
    basic::Vec2 drag_pos_;
    Vector<Coming> coming_;
    Vector<Going> going_;
};

Wayland::Wayland() {
    if (!x.load() || !(display_ = x.wl_display_connect(nullptr))) return;
    fcntl(x.wl_display_get_fd(display_), F_SETFD, FD_CLOEXEC);
    // (The display is an object too: its second request gives the registry.)
    registry_ = listen<&Wayland::registry_event>(
        x.make(reinterpret_cast<Proxy *>(display_), 1, wl::registry::interface, {Argument()}, 1));
    // What there is; then what each of that tells.
    if (x.wl_display_roundtrip(display_) < 0 || x.wl_display_roundtrip(display_) < 0) return;
    usable_ = compositor_ && wm_;
}

Wayland::~Wayland() {
    if (registry_) x.wl_display_dispatch_pending(display_);    // (as in destroy_window)
    while (!windows_.empty()) remove(*windows_.back());
    for (Theme &t : themes_)
        if (t.theme) x.wl_cursor_theme_destroy(t.theme);
    for (Coming &c : coming_) close(c.file);
    for (Going &g : going_) close(g.file);
    if (compose_) x.xkb_compose_state_unref(compose_);
    if (keys_) x.xkb_state_unref(keys_);
    if (keymap_) x.xkb_keymap_unref(keymap_);
    if (xkb_) x.xkb_context_unref(xkb_);
    if (!display_) return;
    for (Proxy *p : objects_) x.wl_proxy_destroy(p);
    x.wl_display_flush(display_);
    x.wl_display_disconnect(display_);
}

void Wayland::registry_event(Proxy *, std::uint32_t event, Argument *a) {
    const std::uint32_t name = a[0].u;
    if (event == wl::registry::global_remove) {
        if (name == seat_name_ && seat_) {
            Argument nothing(std::uint32_t{0});
            seat_event(seat_, wl::seat::capabilities, &nothing);
            drop(text_, wl::text_input::destroy);
            release(data_device_, wl::data_device::release, 2);
            release(seat_, wl::seat::release, 5);
        }
        auto o = std::find_if(outputs_.begin(), outputs_.end(), [&](const Output &i) { return i.name == name; });
        if (o == outputs_.end()) return;
        Output gone = *o;
        outputs_.erase(o);
        for (const auto &w : windows_) {
            std::erase(w->outputs, gone.proxy);
            scale_by_outputs(*w);
        }
        release(gone.proxy, wl::output::release, 3);
        return;
    }
    const std::string_view what = a[1].s;
    const std::uint32_t version = a[2].u;
    auto bind = [&](const wl::Interface &i) {
        const std::uint32_t v = std::min(version, static_cast<std::uint32_t>(i.version));
        return x.make(registry_, wl::registry::bind, i, {name, i.name, v, Argument()}, v);
    };
    auto one = [&](Proxy *&into, const wl::Interface &i) {
        if (!into && what == i.name) into = listen<&Wayland::ignore>(bind(i));
    };
    one(compositor_, wl::compositor::interface);
    one(subcompositor_, wl::subcompositor::interface);
    one(shm_, wl::shm::interface);
    one(viewporter_, wl::viewporter::interface);
    one(fractional_, wl::fractional_scale_manager::interface);
    one(decorations_, wl::decoration_manager::interface);
    one(activation_, wl::activation::interface);
    one(shapes_, wl::cursor_shape_manager::interface);
    one(text_inputs_, wl::text_input_manager::interface);
    one(tablets_, wl::tablet_manager::interface);
    one(data_manager_, wl::data_device_manager::interface);
    if (!wm_ && what == wl::wm_base::interface.name) wm_ = listen<&Wayland::wm_event>(bind(wl::wm_base::interface));
    if (what == wl::output::interface.name) {
        Output o;
        o.name = name;
        o.proxy = listen<&Wayland::output_event>(bind(wl::output::interface));
        outputs_.push_back(o);
    }
    if (!seat_ && what == wl::seat::interface.name) {
        seat_ = listen<&Wayland::seat_event>(bind(wl::seat::interface));
        seat_name_ = name;
    }
    // What a seat has beside its devices, whichever of them came first.
    if (!seat_) return;
    if (data_manager_ && !data_device_)
        data_device_ = listen<&Wayland::device_event>(
            x.make(data_manager_, wl::data_device_manager::get_data_device, wl::data_device::interface, {Argument(), seat_}));
    if (text_inputs_ && !text_)
        text_ = listen<&Wayland::text_event>(
            x.make(text_inputs_, wl::text_input_manager::get_text_input, wl::text_input::interface, {Argument(), seat_}));
    if (tablets_ && !tablet_seat_)
        tablet_seat_ = listen<&Wayland::tablets_event>(
            x.make(tablets_, wl::tablet_manager::get_tablet_seat, wl::tablet_seat::interface, {Argument(), seat_}));
}

void Wayland::output_event(Proxy *output, std::uint32_t event, Argument *a) {
    auto o = std::find_if(outputs_.begin(), outputs_.end(), [&](const Output &i) { return i.proxy == output; });
    if (o == outputs_.end()) return;
    if (event == wl::output::geometry) o->turned = (a[7].i & 1) != 0;
    if (event == wl::output::mode && (a[0].u & 1)) {    // the one it has now
        o->width = a[1].i;
        o->height = a[2].i;
    }
    if (event == wl::output::scale) {
        o->scale = std::max(1, a[0].i);
        for (const auto &w : windows_) scale_by_outputs(*w);
    }
}

void Wayland::wm_event(Proxy *wm, std::uint32_t event, Argument *a) {
    if (event == wl::wm_base::ping) x.send(wm, wl::wm_base::pong, {a[0].u});    // still here
}

void Wayland::buffer_event(Proxy *buffer, std::uint32_t event, Argument *) {
    if (event == wl::buffer::release) drop(buffer, wl::buffer::destroy);
}

// ---- windows ----

Wayland::Win *Wayland::find(WindowId id) noexcept {
    return find_if([id](const Win &w) { return w.id == id; });
}

Wayland::Place Wayland::find_surface(const Proxy *surface) noexcept {
    if (!surface) return {};
    for (auto &w : windows_) {
        if (w->surface == surface) return {w.get(), contents};
        for (int i = title_bar; i < nowhere; ++i)
            if (w->frame[i].surface == surface) return {w.get(), static_cast<Part>(i)};
    }
    return {};
}

bool Wayland::open(const WindowDesc &desc) {
    if (find(0) || lost_) return false;
    WindowDesc d = desc;
    if (d.popup) d.popup = d.decorated = false;    // (it has no parent)
    make(d, 0);
    Win *w = find(0);
    if (!w) return false;
    // The program that started this one lets it come to the front.
    if (const char *token = std::getenv("XDG_ACTIVATION_TOKEN"); token && activation_) {
        x.send(activation_, wl::activation::activate, {token, w->surface});
        unsetenv("XDG_ACTIVATION_TOKEN");
    }
    return true;
}

WindowId Wayland::create_window(const WindowDesc &desc) {
    if (desc.popup && !find(desc.parent)) return 0;
    WindowId id = make(desc, next_);
    if (id) ++next_;
    return id;
}

int whole(float v) noexcept { return static_cast<int>(std::lround(std::clamp(v, -30000.0f, 30000.0f))); }

/* Where a popup goes: a point in its parent's frame, and how far from it. (The point has to be
   inside; the popup may be anywhere.) */
Proxy *Wayland::positioner(const Win &w, const Win &parent) {
    Proxy *p = x.make(wm_, wl::wm_base::create_positioner, wl::positioner::interface, {Argument()});
    if (!p) return nullptr;
    const int top = above(parent);
    const int ax = std::clamp(w.x, 0, parent.width - 1), ay = std::clamp(w.y + top, 0, parent.height + top - 1);
    x.send(p, wl::positioner::set_size, {w.width, w.height});
    x.send(p, wl::positioner::set_anchor_rect, {ax, ay, 1, 1});
    x.send(p, wl::positioner::set_anchor, {std::uint32_t{5}});     // the top left corner
    x.send(p, wl::positioner::set_gravity, {std::uint32_t{8}});    // to the bottom right
    x.send(p, wl::positioner::set_offset, {w.x - ax, w.y + top - ay});
    // On to the screen: moved, or smaller at last.
    x.send(p, wl::positioner::set_constraint_adjustment, {std::uint32_t{1 | 2 | 16 | 32}});
    return p;
}

WindowId Wayland::make(const WindowDesc &desc, WindowId id) {
    if (lost_) return 0;
    Win *parent = id == 0 ? nullptr : find(desc.parent);
    auto made = std::make_unique<Win>();
    Win &w = *made;
    w.id = id;
    w.parent = desc.parent;
    w.popup = desc.popup;
    w.resizable = desc.resizable;
    w.decorated = desc.decorated && !desc.popup;
    w.x = whole(desc.rect.x);
    w.y = whole(desc.rect.y);
    w.width = w.free_width = std::max(1, whole(desc.rect.w));
    w.height = w.free_height = std::max(1, whole(desc.rect.h));
    if (const Win *like = parent ? parent : find(0)) w.scale = like->scale;
    else if (outputs_.size() == 1) w.scale = static_cast<float>(outputs_[0].scale);

    w.surface = listen<&Wayland::surface_event>(
        x.make(compositor_, wl::compositor::create_surface, wl::surface::interface, {Argument()}));
    if (!w.surface) return 0;
    if (viewporter_ && fractional_) {
        w.viewport = keep(x.make(viewporter_, wl::viewporter::get_viewport, wl::viewport::interface, {Argument(), w.surface}));
        w.fractional = listen<&Wayland::fractional_event>(x.make(fractional_, wl::fractional_scale_manager::get_fractional_scale,
                                                                 wl::fractional_scale::interface, {Argument(), w.surface}));
    }
    w.shell = listen<&Wayland::shell_event>(
        x.make(wm_, wl::wm_base::get_xdg_surface, wl::xdg_surface::interface, {Argument(), w.surface}));
    if (w.popup) {
        Proxy *place = positioner(w, *parent);
        w.role = listen<&Wayland::popup_event>(
            x.make(w.shell, wl::xdg_surface::get_popup, wl::popup::interface, {Argument(), parent->shell, place}));
        x.send(place, wl::positioner::destroy);
        x.wl_proxy_destroy(place);
    } else {
        w.role = listen<&Wayland::toplevel_event>(
            x.make(w.shell, wl::xdg_surface::get_toplevel, wl::toplevel::interface, {Argument()}));
        x.send(w.role, wl::toplevel::set_app_id, {program_invocation_short_name});
        if (parent && (desc.tool || desc.parent != 0)) {
            const Win *top = parent;
            while (top && top->popup) top = find(top->parent);
            if (top) x.send(w.role, wl::toplevel::set_parent, {top->role});
        }
        if (decorations_) {
            w.decoration = listen<&Wayland::decoration_event>(x.make(decorations_, wl::decoration_manager::get_toplevel_decoration,
                                                                     wl::decoration::interface, {Argument(), w.role}));
            x.send(w.decoration, wl::decoration::set_mode, {std::uint32_t{desc.decorated ? 2u : 1u}});
        }
    }
    windows_.push_back(std::move(made));
    set_window_title(id, desc.title);
    set_scale(w, w.scale);
    x.send(w.surface, wl::surface::commit);
    // It may be drawn once the compositor has said how large it is.
    for (const double end = now() + 2.0; !w.configured && !lost_ && now() < end;) {
        if (x.wl_display_roundtrip(display_) < 0) lose();
        else if (!w.configured) ::poll(nullptr, 0, 2);
    }
    if (!lost_) return id;
    remove(w);
    return 0;
}

void Wayland::remove(Win &w) {
    std::erase_if(fingers_, [&w](const Finger &f) { return f.window == w.id; });
    std::erase_if(tokens_, [&w](const auto &t) { return t.second == w.id; });
    if (mouse_.part != nowhere && mouse_.window == w.id) mouse_.part = nowhere;
    for (auto &p : pens_)
        if (p->window == w.id) {
            p->part = nowhere;
            p->pointer = 0;
        }
    if (has_keys_ && keys_to_ == w.id) has_keys_ = false, repeating_ = 0;
    if (has_text_ && text_to_ == w.id) has_text_ = false;
    if (drag_.proxy && drag_window_ == w.id) drop_offer(drag_);
    drop(w.decoration, wl::decoration::destroy);
    for (Piece &p : w.frame) {
        drop(p.viewport, wl::viewport::destroy);
        drop(p.sub, wl::subsurface::destroy);
        drop(p.surface, wl::surface::destroy);
    }
    drop(w.fractional, wl::fractional_scale::destroy);
    drop(w.viewport, wl::viewport::destroy);
    drop(w.role, wl::toplevel::destroy);    // (a popup's has the same number)
    drop(w.shell, wl::xdg_surface::destroy);
    drop(w.surface, wl::surface::destroy);
    x.wl_display_flush(display_);
    std::erase_if(windows_, [&w](const auto &p) { return p.get() == &w; });
}

void Wayland::destroy_window(WindowId window) {
    if (window == 0 || !find(window)) return;
    // What came is handled first: libwayland leaks a surface that events still speak of.
    if (!lost_ && x.wl_display_dispatch_pending(display_) < 0) lose();
    // (The last first: a compositor wants popups closed in that order.)
    while (Win *child = [&]() -> Win * {
        for (std::size_t i = windows_.size(); i-- > 0;)
            if (windows_[i]->id != 0 && windows_[i]->parent == window) return windows_[i].get();
        return nullptr;
    }())
        destroy_window(child->id);
    if (Win *w = find(window)) remove(*w);
    forget_events(window);
}

basic::Vec2 Wayland::window_size(WindowId window) const {
    const Win *w = find(window);
    return w ? basic::Vec2{static_cast<float>(w->width), static_cast<float>(w->height)} : basic::Vec2{};
}
float Wayland::window_scale(WindowId window) const {
    const Win *w = find(window);
    return w ? w->scale : 1.0f;
}
/* (None while it may not be drawn yet, or no longer.) */
WindowSystem::Pixels Wayland::framebuffer_size(WindowId window) const {
    const Win *w = find(window);
    if (!w || !w->configured || lost_) return {};
    auto pixels = [w](int v) { return static_cast<std::uint32_t>(std::max(1l, std::lround(static_cast<float>(v) * w->scale))); };
    return {pixels(w->width), pixels(w->height)};
}
bool Wayland::window_shown(WindowId window) const {
    const Win *w = find(window);
    return w && w->configured && !w->suspended && !lost_;
}
NativeWindow Wayland::native(WindowId window) const {
    const Win *w = find(window);
    if (!w) return {};
    return {NativeWindow::Kind::wayland, w->surface, display_};
}

/* Only the size of an ordinary window: its place is the user's and the compositor's. */
void Wayland::set_window_rect(WindowId window, basic::Rect rect) {
    Win *w = find(window);
    if (!w || lost_) return;
    const int width = std::max(1, whole(rect.w)), height = std::max(1, whole(rect.h));
    if (w->popup) {
        w->x = whole(rect.x);
        w->y = whole(rect.y);
        resized(*w, width, height);
        const Win *parent = find(w->parent);
        if (!parent || x.wl_proxy_get_version(w->role) < 3) return;
        Proxy *place = positioner(*w, *parent);
        x.send(w->role, wl::popup::reposition, {place, std::uint32_t{0}});
        x.send(place, wl::positioner::destroy);
        x.wl_proxy_destroy(place);
        return;
    }
    w->free_width = width;
    w->free_height = height;
    if (!w->maximized && !w->fullscreen && !w->tiled) resized(*w, width, height);
}

void Wayland::set_window_title(WindowId window, std::string_view title) {
    Win *w = find(window);
    if (!w || w->popup || lost_) return;
    w->title = short_text(title);
    x.send(w->role, wl::toplevel::set_title, {w->title.c_str()});
    if (!w->configured || !framed(*w)) return;
    paint_title(*w);
    events_.push_back(event(*w, EventType::window_restore));    // it shows with the next frame
}

/* The compositor decides, by what the user did last here. */
void Wayland::focus_window(WindowId window) {
    Win *w = find(window);
    if (!w || w->popup || !activation_ || lost_) return;
    Proxy *token = listen<&Wayland::token_event>(
        x.make(activation_, wl::activation::get_activation_token, wl::activation_token::interface, {Argument()}));
    if (!token) return;
    if (seat_ && serial_) x.send(token, wl::activation_token::set_serial, {serial_, seat_});
    if (const Win *from = find_if([](const Win &i) { return i.focused; }))
        x.send(token, wl::activation_token::set_surface, {from->surface});
    x.send(token, wl::activation_token::commit);
    tokens_.emplace_back(token, window);
}

void Wayland::token_event(Proxy *token, std::uint32_t, Argument *a) {
    auto t = std::find_if(tokens_.begin(), tokens_.end(), [&](const auto &i) { return i.first == token; });
    if (t != tokens_.end()) {
        if (const Win *w = find(t->second)) x.send(activation_, wl::activation::activate, {a[0].s, w->surface});
        tokens_.erase(t);
    }
    drop(token, wl::activation_token::destroy);
}

/* Nobody can tell where the window is. A popup may go as far as the screen can reach from it, and
   the compositor moves one that would leave the screen. */
basic::Rect Wayland::work_area(WindowId window) {
    const Win *w = find(window);
    if (!w) return {};
    const auto width = static_cast<float>(w->width), height = static_cast<float>(w->height);
    const Win *top = w;
    while (top->popup && find(top->parent)) top = find(top->parent);
    float sw = static_cast<float>(top->bounds_width), sh = static_cast<float>(top->bounds_height);
    for (const Output &o : outputs_) {
        if (sw > 0.0f && sh > 0.0f) break;
        if (!top->outputs.empty() && top->outputs[0] != o.proxy) continue;
        const float scale = std::max(1.0f, top->scale);
        sw = static_cast<float>(o.turned ? o.height : o.width) / scale;
        sh = static_cast<float>(o.turned ? o.width : o.height) / scale;
    }
    sw = std::max(sw, width);
    sh = std::max(sh, height);
    return {width - sw, height - sh, 2.0f * sw - width, 2.0f * sh - height};
}

bool Wayland::map_point(WindowId from, WindowId to, basic::Vec2 &at) {
    const Win *a = find(from), *b = find(to);
    if (!a || !b) return false;
    basic::Vec2 p = at;
    for (; a->popup && find(a->parent); a = find(a->parent)) p = {p.x + static_cast<float>(a->x), p.y + static_cast<float>(a->y)};
    for (; b->popup && find(b->parent); b = find(b->parent)) p = {p.x - static_cast<float>(b->x), p.y - static_cast<float>(b->y)};
    if (a != b) return false;
    at = p;
    return true;
}

void Wayland::toplevel_event(Proxy *toplevel, std::uint32_t event_, Argument *a) {
    Win *w = find_if([&](const Win &i) { return i.role == toplevel; });
    if (!w) return;
    auto each = [&](const wl::Array *all, auto &&f) {
        for (std::size_t i = 0; i < all->size / 4; ++i) f(static_cast<const std::uint32_t *>(all->data)[i]);
    };
    switch (event_) {
    case wl::toplevel::configure:
        w->next.width = a[0].i;
        w->next.height = a[1].i;
        w->next.maximized = w->next.fullscreen = w->next.active = w->next.tiled = w->next.suspended = false;
        each(a[2].a, [&](std::uint32_t state) {
            if (state == 1) w->next.maximized = true;
            if (state == 2) w->next.fullscreen = true;
            if (state == 4) w->next.active = true;
            if (state >= 5 && state <= 8) w->next.tiled = true;
            if (state == 9) w->next.suspended = true;
        });
        break;
    case wl::toplevel::close:
        events_.push_back(event(*w, EventType::window_close));
        break;
    case wl::toplevel::configure_bounds:
        w->bounds_width = a[0].i;
        w->bounds_height = a[1].i;
        break;
    case wl::toplevel::wm_capabilities:
        w->can_minimize = w->can_maximize = false;
        each(a[0].a, [&](std::uint32_t can) {
            if (can == 2) w->can_maximize = true;
            if (can == 4) w->can_minimize = true;
        });
        break;
    default:
        break;
    }
}

void Wayland::popup_event(Proxy *popup, std::uint32_t event_, Argument *a) {
    Win *w = find_if([&](const Win &i) { return i.role == popup; });
    if (!w) return;
    if (event_ == wl::popup::configure) {
        w->next.x = a[0].i;
        w->next.y = a[1].i;
        w->next.width = a[2].i;
        w->next.height = a[3].i;
    } else if (event_ == wl::popup::popup_done) {
        events_.push_back(event(*w, EventType::window_close));    // the compositor closed it
    }
}

void Wayland::decoration_event(Proxy *decoration, std::uint32_t, Argument *a) {
    if (Win *w = find_if([&](const Win &i) { return i.decoration == decoration; })) w->next.by_compositor = a[0].u == 2;
}

void Wayland::shell_event(Proxy *shell, std::uint32_t, Argument *a) {
    Win *w = find_if([&](const Win &i) { return i.shell == shell; });
    if (!w) return;
    x.send(shell, wl::xdg_surface::ack_configure, {a[0].u});
    become_next(*w);
}

/* A window becomes what the compositor said. It shows with the next frame that is drawn, all at
   once: the frame's surfaces wait for the contents. */
void Wayland::become_next(Win &w) {
    const auto &n = w.next;
    const bool first = !std::exchange(w.configured, true);
    if (w.popup) {
        const Win *parent = find(w.parent);
        w.x = n.x;
        w.y = n.y - (parent ? above(*parent) : 0);
        const int width = n.width > 0 ? n.width : w.width, height = n.height > 0 ? n.height : w.height;
        const bool other = width != w.width || height != w.height;
        if (first || other) resized(w, width, height);
        if (first) events_.push_back(event(w, EventType::window_restore));
        return;
    }
    const bool look = first || w.by_compositor != n.by_compositor || w.maximized != n.maximized ||
                      w.fullscreen != n.fullscreen || w.tiled != n.tiled || w.active != n.active;
    const bool hidden = n.suspended && !w.suspended, back = !n.suspended && w.suspended;
    w.by_compositor = n.by_compositor;
    w.maximized = n.maximized;
    w.fullscreen = n.fullscreen;
    w.tiled = n.tiled;
    w.active = n.active;
    w.suspended = n.suspended;
    const bool free = !w.maximized && !w.fullscreen && !w.tiled;
    const int width = n.width > 0 ? n.width : w.free_width;
    const int height = n.height > 0 ? std::max(1, n.height - above(w)) : w.free_height;
    if (free) {
        w.free_width = width;
        w.free_height = height;
    }
    if (look || width != w.width || height != w.height) resized(w, width, height);
    if (!keyboard_ && look) focus(w, w.active);    // (else the keyboard's coming says it)
    if (hidden) events_.push_back(event(w, EventType::window_minimize));
    if (back || (look && !hidden)) events_.push_back(event(w, EventType::window_restore));
}

/* The contents have another size, or the frame around them. */
void Wayland::resized(Win &w, int width, int height) {
    const bool other = width != w.width || height != w.height;
    w.width = width;
    w.height = height;
    if (w.viewport) x.send(w.viewport, wl::viewport::set_destination, {width, height});
    if (!w.configured) return;
    const int top = above(w);
    x.send(w.shell, wl::xdg_surface::set_window_geometry, {0, -top, width, height + top});
    if (!w.popup) {
        const int fixed_width = w.resizable ? 0 : w.free_width, fixed_height = w.resizable ? 0 : w.free_height + top;
        x.send(w.role, wl::toplevel::set_max_size, {fixed_width, fixed_height});
        x.send(w.role, wl::toplevel::set_min_size,
               {w.resizable && top > 0 ? 3 * button_width : fixed_width, w.resizable && top > 0 ? top + 1 : fixed_height});
        lay_out_frame(w);
    }
    if (!other) return;
    Event e = event(w, EventType::window_resize);
    e.size = window_size(w.id);
    events_.push_back(e);
}

void Wayland::surface_event(Proxy *surface, std::uint32_t event_, Argument *a) {
    Win *w = find_if([&](const Win &i) { return i.surface == surface; });
    if (!w) return;
    if (event_ == wl::surface::enter || event_ == wl::surface::leave) {
        std::erase(w->outputs, a[0].o);
        if (event_ == wl::surface::enter && a[0].o) w->outputs.push_back(a[0].o);
        scale_by_outputs(*w);
    } else if (event_ == wl::surface::preferred_buffer_scale && !w->fractional) {
        w->scale_told = true;
        set_scale(*w, static_cast<float>(std::max(1, a[0].i)));
    }
}

void Wayland::fractional_event(Proxy *fractional, std::uint32_t, Argument *a) {
    Win *w = find_if([&](const Win &i) { return i.fractional == fractional; });
    if (!w || a[0].u == 0) return;
    w->scale_told = true;
    set_scale(*w, static_cast<float>(a[0].u) / 120.0f);
}

/* The largest of the screens that it is on. */
void Wayland::scale_by_outputs(Win &w) {
    if (w.scale_told) return;
    int most = 0;
    for (const Output &o : outputs_)
        if (std::find(w.outputs.begin(), w.outputs.end(), o.proxy) != w.outputs.end()) most = std::max(most, o.scale);
    if (most > 0) set_scale(w, static_cast<float>(most));
}

void Wayland::set_scale(Win &w, float scale) {
    const bool other = scale != w.scale;
    w.scale = scale;
    if (w.viewport) x.send(w.viewport, wl::viewport::set_destination, {w.width, w.height});
    else if (x.wl_proxy_get_version(w.surface) >= 3)
        x.send(w.surface, wl::surface::set_buffer_scale, {static_cast<int>(scale)});
    if (!other) return;
    Event e = event(w, EventType::window_scale);
    e.scale = scale;
    events_.push_back(e);
    if (w.configured) lay_out_frame(w);
    if (mouse_.part != nowhere && mouse_.window == w.id) show_cursor(mouse_, false);
}

/* The compositor is gone, and every window with it. The program hears that its main one closes. */
void Wayland::lose() {
    if (std::exchange(lost_, true)) return;
    repeating_ = 0;
    if (const Win *w = find(0)) events_.push_back(event(*w, EventType::window_close));
}

// ---- frames: a title bar and borders where the compositor draws none ----

constexpr std::uint32_t frame_color = 0xFF2B2D30, frame_line = 0xFF4A4D52, still_color = 0xFF36383C,
                        title_color = 0xFFE6E6E6, still_title = 0xFF9A9CA0;

std::uint32_t mix(std::uint32_t under, std::uint32_t over, float amount) noexcept {
    std::uint32_t out = 0;
    for (int i = 0; i < 32; i += 8) {
        const auto a = static_cast<float>(under >> i & 255), b = static_cast<float>(over >> i & 255);
        out |= static_cast<std::uint32_t>(a + (b - a) * amount + 0.5f) << i;
    }
    return out;
}

/* Gives a surface of the frame its picture, `at` in the contents' coordinates. */
void Wayland::show(Win &w, Part part, const Vector<std::uint32_t> &pixels, int width, int height, basic::Rect at) {
    Piece &p = w.frame[part];
    if (!p.surface) {
        p.surface = listen<&Wayland::ignore>(
            x.make(compositor_, wl::compositor::create_surface, wl::surface::interface, {Argument()}));
        p.sub = keep(x.make(subcompositor_, wl::subcompositor::get_subsurface, wl::subsurface::interface,
                            {Argument(), p.surface, w.surface}));
        if (w.viewport)
            p.viewport = keep(x.make(viewporter_, wl::viewporter::get_viewport, wl::viewport::interface, {Argument(), p.surface}));
    }
    const std::size_t bytes = pixels.size() * 4;
    const int file = memfd_create("finlet-frame", MFD_CLOEXEC);
    if (file < 0) return;
    void *memory = MAP_FAILED;
    if (ftruncate(file, static_cast<off_t>(bytes)) == 0) memory = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
    if (memory != MAP_FAILED) {
        std::memcpy(memory, pixels.data(), bytes);
        munmap(memory, bytes);
        Proxy *pool = x.make(shm_, wl::shm::create_pool, wl::shm_pool::interface, {Argument(), wl::Fd{file}, static_cast<int>(bytes)});
        Proxy *buffer = listen<&Wayland::buffer_event>(x.make(pool, wl::shm_pool::create_buffer, wl::buffer::interface,
                                                             {Argument(), 0, width, height, width * 4, std::uint32_t{0}}));
        x.send(pool, wl::shm_pool::destroy);
        x.wl_proxy_destroy(pool);
        x.send(p.sub, wl::subsurface::set_position, {whole(at.x), whole(at.y)});
        x.send(p.surface, wl::surface::attach, {buffer, 0, 0});
        if (p.viewport) x.send(p.viewport, wl::viewport::set_destination, {whole(at.w), whole(at.h)});
        else if (x.wl_proxy_get_version(p.surface) >= 3)
            x.send(p.surface, wl::surface::set_buffer_scale, {static_cast<int>(w.scale)});
        x.send(p.surface, wl::surface::damage, {0, 0, 0x7FFFFFFF, 0x7FFFFFFF});
        x.send(p.surface, wl::surface::commit);
    }
    close(file);
}

void Wayland::lay_out_frame(Win &w) {
    const bool frame = framed(w);
    if (frame) paint_title(w);
    for (Part part : {title_bar, top_edge, left_edge, right_edge, bottom_edge}) {
        if (frame && (part == title_bar || !w.maximized)) {
            if (part != title_bar) paint_edge(w, part);
        } else if (w.frame[part].surface) {
            x.send(w.frame[part].surface, wl::surface::attach, {static_cast<Proxy *>(nullptr), 0, 0});
            x.send(w.frame[part].surface, wl::surface::commit);
        }
    }
}

/* A line around the window, and beside it nothing to see, but to take hold of. */
void Wayland::paint_edge(Win &w, Part part) {
    const bool flat = part == top_edge || part == bottom_edge;
    basic::Rect at{static_cast<float>(-border), static_cast<float>(-title_height - border),
                   static_cast<float>(w.width + 2 * border), static_cast<float>(border)};
    if (part == bottom_edge) at.y = static_cast<float>(w.height);
    if (!flat) at = {part == left_edge ? at.x : static_cast<float>(w.width), static_cast<float>(-title_height),
                     static_cast<float>(border), static_cast<float>(w.height + title_height)};
    const int width = whole(at.w * w.scale), height = whole(at.h * w.scale);
    const int line = std::max(1, static_cast<int>(w.scale)), thick = whole(static_cast<float>(border) * w.scale);
    Vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0u);
    for (int py = 0; py < height; ++py)
        for (int px = 0; px < width; ++px) {
            const bool on = part == top_edge      ? py >= height - line && px >= thick - line && px < width - thick + line
                            : part == bottom_edge ? py < line && px >= thick - line && px < width - thick + line
                            : part == left_edge   ? px >= width - line
                                                  : px < line;
            if (on) pixels[static_cast<std::size_t>(py) * static_cast<std::size_t>(width) + static_cast<std::size_t>(px)] = frame_line;
        }
    show(w, part, pixels, width, height, at);
}

void Wayland::paint_title(Win &w) {
    const int width = std::max(1, whole(static_cast<float>(w.width) * w.scale));
    const int height = whole(static_cast<float>(title_height) * w.scale);
    const std::uint32_t back = w.active ? frame_color : still_color, ink = w.active ? title_color : still_title;
    Vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), back);
    auto pixel = [&](int px, int py) -> std::uint32_t & {
        return pixels[static_cast<std::size_t>(py) * static_cast<std::size_t>(width) + static_cast<std::size_t>(px)];
    };
    struct Line {
        float x0, y0, x1, y1;    // from the middle of the button
    };
    static constexpr Line minimize[] = {{-5, 0, 5, 0}}, close[] = {{-5, -5, 5, 5}, {-5, 5, 5, -5}},
                          maximize[] = {{-5, -5, 5, -5}, {5, -5, 5, 5}, {5, 5, -5, 5}, {-5, 5, -5, -5}},
                          restore[] = {{-5, -2, 2, -2}, {2, -2, 2, 5}, {2, 5, -5, 5}, {-5, 5, -5, -2}, {-2, -5, 5, -5}, {5, -5, 5, 2}};
    int buttons = 0;
    for (Button b : {close_button, maximize_button, minimize_button}) {
        const float right = static_cast<float>(w.width - buttons * button_width);
        if (button_at(w, right - 1.0f) != b) continue;
        ++buttons;
        const float cx = right - static_cast<float>(button_width) * 0.5f, cy = static_cast<float>(title_height) * 0.5f;
        const std::span<const Line> lines = b == close_button      ? std::span<const Line>(close)
                                            : b == minimize_button ? std::span<const Line>(minimize)
                                            : w.maximized          ? std::span<const Line>(restore)
                                                                   : std::span<const Line>(maximize);
        for (int py = 0; py < height; ++py)
            for (int px = std::max(0, whole((right - static_cast<float>(button_width)) * w.scale)); px < std::min(width, whole(right * w.scale)); ++px) {
                std::uint32_t &to = pixel(px, py);
                if (w.hot == b) to = b == close_button ? 0xFFC42B1C : mix(back, title_color, 0.12f);
                const float x0 = (static_cast<float>(px) + 0.5f) / w.scale - cx, y0 = (static_cast<float>(py) + 0.5f) / w.scale - cy;
                float cover = 0.0f;
                for (const Line &l : lines) {
                    const float dx = l.x1 - l.x0, dy = l.y1 - l.y0;
                    const float t = std::clamp(((x0 - l.x0) * dx + (y0 - l.y0) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
                    const float far = std::hypot(x0 - l.x0 - dx * t, y0 - l.y0 - dy * t);
                    cover = std::max(cover, std::clamp((0.55f - far) * w.scale + 0.5f, 0.0f, 1.0f));
                }
                to = mix(to, ink, cover);
            }
    }
    draw_title(w, pixels, width, height, whole(12.0f * w.scale),
               whole(static_cast<float>(w.width - buttons * button_width - 8) * w.scale));
    show(w, title_bar, pixels, width, height,
         {0.0f, static_cast<float>(-title_height), static_cast<float>(w.width), static_cast<float>(title_height)});
}

/* The title in the system's font, between two columns. */
void Wayland::draw_title(Win &w, Vector<std::uint32_t> &pixels, int width, int height, int left, int right) {
    if (w.title.empty() || right <= left) return;
    // (The fonts of the other scripts are large: only for a title that needs one.)
    const bool all = std::any_of(w.title.begin(), w.title.end(), [](char c) { return static_cast<unsigned char>(c) >= 0xD0; });
    if (!fonts_ || (all && !all_fonts_)) {
        fonts_ = std::make_unique<Fonts>();
        all_fonts_ = all;
        Vector<FontId> others;
        for (const SystemFont &f : ui_fonts(all))
            if (FontId id = fonts_->add(f.file, f.face)) others.push_back(id);
        if (!others.empty()) others.erase(others.begin());
        fonts_->set_fallbacks(others);
    }
    if (fonts_->default_font() == 0) return;
    constexpr float size = 13.0f;
    DrawList list;
    fonts_->begin_frame();
    const float line = static_cast<float>(title_height) * 0.5f - size * 0.65f;
    fonts_->draw(list, fonts_->default_font(), size, w.title,
                 vec2(static_cast<float>(left) / w.scale, line + fonts_->baseline(fonts_->default_font(), size)),
                 rgba8(255, 255, 255), 1.0f, w.scale);
    Vector<TextureRequest> made;
    fonts_->forget_textures();    // so that it gives all of them
    fonts_->end_frame(made);
    const std::uint32_t ink = w.active ? title_color : still_title;
    for (const DrawCmd &c : list.commands()) {
        auto page = std::find_if(made.begin(), made.end(), [&](const TextureRequest &r) { return r.id == c.texture; });
        if (page == made.end()) continue;
        for (std::uint32_t i = c.index_offset; i + 6 <= c.index_offset + c.index_count; i += 6) {
            // A glyph's rectangle, whose pixels are the window's.
            basic::Vec2 at{1.0e9f, 1.0e9f}, from = at, to{};
            for (std::uint32_t k = i; k < i + 6; ++k) {
                const Vertex &v = list.vertices()[list.indices()[k]];
                at = {std::min(at.x, v.pos.x), std::min(at.y, v.pos.y)};
                from = {std::min(from.x, v.uv.x), std::min(from.y, v.uv.y)};
                to = {std::max(to.x, v.uv.x), std::max(to.y, v.uv.y)};
            }
            const int px = whole(at.x * w.scale), py = whole(at.y * w.scale);
            const int gx = whole(from.x * static_cast<float>(page->width)), gy = whole(from.y * static_cast<float>(page->height));
            const int gw = whole(to.x * static_cast<float>(page->width)) - gx, gh = whole(to.y * static_cast<float>(page->height)) - gy;
            for (int row = std::max(0, -py); row < gh && py + row < height; ++row)
                for (int column = std::max(0, left - px); column < gw && px + column < std::min(right, width); ++column) {
                    const std::uint8_t cover = page->pixels[static_cast<std::size_t>(gy + row) * page->row_bytes + static_cast<std::size_t>(gx + column)];
                    std::uint32_t &p = pixels[static_cast<std::size_t>(py + row) * static_cast<std::size_t>(width) + static_cast<std::size_t>(px + column)];
                    p = mix(p, ink, static_cast<float>(cover) / 255.0f);
                }
        }
    }
}

Wayland::Button Wayland::button_at(const Win &w, float at) const noexcept {
    float right = static_cast<float>(w.width);
    for (Button b : {close_button, maximize_button, minimize_button}) {
        if ((b == maximize_button && !(w.can_maximize && w.resizable)) || (b == minimize_button && !w.can_minimize)) continue;
        if (at < right && at >= right - static_cast<float>(button_width)) return b;
        right -= static_cast<float>(button_width);
    }
    return no_button;
}

/* Which side or corner is pulled there, as the protocol numbers them: the sum of its sides. */
std::uint32_t Wayland::edge_at(const Win &w, Part part, basic::Vec2 pos) const noexcept {
    if (!w.resizable || part == contents || part == title_bar || part == nowhere) return 0;
    constexpr float corner = 2.0f * static_cast<float>(border);
    std::uint32_t edge = 0;
    if (part == top_edge || part == bottom_edge) {
        edge = part == top_edge ? 1 : 2;
        if (pos.x < corner) edge |= 4;
        else if (pos.x >= static_cast<float>(w.width + 2 * border) - corner) edge |= 8;
    } else {
        edge = part == left_edge ? 4 : 8;
        if (pos.y < corner * 0.5f) edge |= 1;
        else if (pos.y >= static_cast<float>(w.height + title_height) - corner * 0.5f) edge |= 2;
    }
    return edge;
}

Cursor Wayland::cursor_at(const Win &w, Part part, basic::Vec2 pos) const noexcept {
    if (part == contents) return w.cursor;
    switch (edge_at(w, part, pos)) {
    case 1: case 2: return Cursor::resize_ns;
    case 4: case 8: return Cursor::resize_ew;
    case 5: case 10: return Cursor::resize_nwse;
    case 6: case 9: return Cursor::resize_nesw;
    default: return Cursor::arrow;
    }
}

void Wayland::hover(Win &w, Button button) {
    if (w.hot == button) return;
    w.hot = button;
    if (!framed(w)) return;
    paint_title(w);
    events_.push_back(event(w, EventType::window_restore));
}

void Wayland::press_frame(Win &w, Part part, basic::Vec2 pos, std::uint32_t serial, bool second) {
    if (part != title_bar) {
        if (const std::uint32_t edge = edge_at(w, part, pos); edge && !second)
            x.send(w.role, wl::toplevel::resize, {seat_, serial, edge});
        return;
    }
    if (second) {
        x.send(w.role, wl::toplevel::show_window_menu, {seat_, serial, whole(pos.x), whole(pos.y) - title_height});
        return;
    }
    pushed_ = button_at(w, pos.x);
    if (pushed_ != no_button) return;
    const double at = now();
    if (at - std::exchange(pushed_at_, at) < 0.4) {
        pushed_at_ = -1.0;
        push(w, maximize_button);
    } else {
        x.send(w.role, wl::toplevel::move, {seat_, serial});
    }
}

void Wayland::push(Win &w, Button button) {
    if (button == close_button) events_.push_back(event(w, EventType::window_close));
    if (button == minimize_button) x.send(w.role, wl::toplevel::set_minimized);
    if (button == maximize_button && w.can_maximize && w.resizable)
        x.send(w.role, w.maximized ? wl::toplevel::unset_maximized : wl::toplevel::set_maximized);
}

// ---- the loop ----

void Wayland::take(bool) {
    if (!lost_) {
        while (x.wl_display_prepare_read(display_) != 0)
            if (x.wl_display_dispatch_pending(display_) < 0) return lose();
        x.wl_display_flush(display_);
        pollfd file{x.wl_display_get_fd(display_), POLLIN, 0};
        if (::poll(&file, 1, 0) > 0) {
            if (x.wl_display_read_events(display_) < 0) return lose();
        } else {
            x.wl_display_cancel_read(display_);
        }
        if (x.wl_display_dispatch_pending(display_) < 0) return lose();
    }
    move_data();
    repeat_key();
    if (!lost_) x.wl_display_flush(display_);
}

bool Wayland::wait(double seconds) {
    if (read_ == events_.size()) sleep(seconds, -1);
    return true;
}

void Wayland::sleep(double seconds, int file) {
    const std::size_t had = events_.size();
    while (!lost_ && x.wl_display_prepare_read(display_) != 0) {
        if (x.wl_display_dispatch_pending(display_) < 0) lose();
        if (events_.size() != had) return;
    }
    Vector<pollfd> files{{file < 0 ? wake_[0] : file, POLLIN, 0}};
    for (const Coming &c : coming_) files.push_back({c.file, POLLIN, 0});
    for (const Going &g : going_) files.push_back({g.file, POLLOUT, 0});
    const bool reading = !lost_;
    if (reading) {
        const bool full = x.wl_display_flush(display_) < 0 && errno == EAGAIN;
        files.push_back({x.wl_display_get_fd(display_), static_cast<short>(full ? POLLIN | POLLOUT : POLLIN), 0});
    }
    if (repeating_) {
        const double left = std::max(0.0, repeat_at_ - now());
        seconds = seconds < 0.0 ? left : std::min(seconds, left);
    }
    const int ms = seconds < 0.0 ? -1 : static_cast<int>(std::min(std::ceil(seconds * 1000.0), 1.0e9));
    ::poll(files.data(), files.size(), ms);
    if (reading) {
        // (What it was is seen when it is taken.)
        if (files.back().revents & ~POLLOUT) x.wl_display_read_events(display_);
        else x.wl_display_cancel_read(display_);
    }
    char gone[64];
    while (file < 0 && read(wake_[0], gone, sizeof gone) > 0) {}
}

// ---- the mouse ----

void Wayland::seat_event(Proxy *, std::uint32_t event_, Argument *a) {
    if (event_ != wl::seat::capabilities) return;
    const bool pointer = a[0].u & 1, keyboard = a[0].u & 2, touch = a[0].u & 4;
    if (pointer && !mouse_.proxy) {
        mouse_.proxy = listen<&Wayland::pointer_event>(x.make(seat_, wl::seat::get_pointer, wl::pointer::interface, {Argument()}));
        if (shapes_)
            mouse_.shape = keep(x.make(shapes_, wl::cursor_shape_manager::get_pointer, wl::cursor_shape_device::interface,
                                       {Argument(), mouse_.proxy}));
    } else if (!pointer && mouse_.proxy) {
        if (Win *w = find(mouse_.window); w && mouse_.part == contents) leave(*w, 0);
        drop(mouse_.shape, wl::cursor_shape_device::destroy);
        drop(mouse_.image, wl::surface::destroy);
        release(mouse_.proxy, wl::pointer::release, 3);
        mouse_ = {};
    }
    if (keyboard && !keyboard_) {
        keyboard_ = listen<&Wayland::keyboard_event>(x.make(seat_, wl::seat::get_keyboard, wl::keyboard::interface, {Argument()}));
    } else if (!keyboard && keyboard_) {
        if (Win *w = find(keys_to_); w && has_keys_) focus(*w, false);
        has_keys_ = false;
        repeating_ = 0;
        release(keyboard_, wl::keyboard::release, 3);
    }
    if (touch && !touch_) {
        touch_ = listen<&Wayland::touch_event>(x.make(seat_, wl::seat::get_touch, wl::touch::interface, {Argument()}));
    } else if (!touch && touch_) {
        touch_event(touch_, wl::touch::cancel, nullptr);
        release(touch_, wl::touch::release, 3);
    }
}

void Wayland::pointer_event(Proxy *, std::uint32_t event_, Argument *a) {
    Win *w = mouse_.part == nowhere ? nullptr : find(mouse_.window);
    switch (event_) {
    case wl::pointer::enter: {
        const Place at = find_surface(a[1].o);
        mouse_.serial = a[0].u;
        mouse_.part = at.part;
        mouse_.pos = {a[2].fixed(), a[3].fixed()};
        pushed_ = no_button;
        if (!at.window) break;
        mouse_.window = at.window->id;
        if (at.part == contents) mouse(*at.window, EventType::pointer_move, PointerButton::none, 0);
        else hover(*at.window, at.part == title_bar ? button_at(*at.window, mouse_.pos.x) : no_button);
        show_cursor(mouse_, false);
        break;
    }
    case wl::pointer::leave:
        if (w && mouse_.part == contents) leave(*w, 0);
        else if (w) hover(*w, no_button);
        mouse_.part = nowhere;
        break;
    case wl::pointer::motion: {
        if (!w) break;
        const Cursor before = cursor_at(*w, mouse_.part, mouse_.pos);
        mouse_.pos = {a[1].fixed(), a[2].fixed()};
        if (mouse_.part == contents) {
            mouse(*w, EventType::pointer_move, PointerButton::none, a[0].u);
            break;
        }
        const bool inside = mouse_.pos.y >= 0.0f && mouse_.pos.y < static_cast<float>(title_height);
        hover(*w, mouse_.part == title_bar && inside ? button_at(*w, mouse_.pos.x) : no_button);
        if (cursor_at(*w, mouse_.part, mouse_.pos) != before) show_cursor(mouse_, false);
        break;
    }
    case wl::pointer::button: {
        const bool down = a[3].u != 0;
        if (down) serial_ = a[0].u;
        const PointerButton b = a[2].u == 0x110   ? PointerButton::left
                                : a[2].u == 0x111 ? PointerButton::right
                                : a[2].u == 0x112 ? PointerButton::middle
                                : a[2].u == 0x113 ? PointerButton::x1
                                : a[2].u == 0x114 ? PointerButton::x2
                                                  : PointerButton::none;
        if (!w || b == PointerButton::none) break;
        if (mouse_.part == contents) {
            mouse(*w, down ? EventType::pointer_down : EventType::pointer_up, b, a[1].u);
        } else if (down && (b == PointerButton::left || b == PointerButton::right)) {
            press_frame(*w, mouse_.part, mouse_.pos, a[0].u, b == PointerButton::right);
        } else if (!down && b == PointerButton::left) {
            if (const Button pushed = std::exchange(pushed_, no_button); pushed != no_button && w->hot == pushed) push(*w, pushed);
        }
        break;
    }
    case wl::pointer::axis:
        if (a[1].u > 1) break;
        wheel_[a[1].u] += a[2].fixed();
        wheel_moved_ = true;
        // (An old compositor tells no frames.)
        if (x.wl_proxy_get_version(mouse_.proxy) < 5) turn_wheel(a[0].u);
        break;
    case wl::pointer::axis_discrete:
    case wl::pointer::axis_value120:
        if (a[0].u > 1) break;
        notches_[a[0].u] += event_ == wl::pointer::axis_discrete ? a[1].i * 120 : a[1].i;
        wheel_notched_ = true;
        break;
    case wl::pointer::frame:
        turn_wheel(0);
        break;
    default:
        break;
    }
}

void Wayland::turn_wheel(std::uint32_t time) {
    Win *w = mouse_.part == contents ? find(mouse_.window) : nullptr;
    // A notch is a line; a touchpad moves by pixels, of which most toolkits take 10 for one.
    basic::Vec2 by = wheel_notched_ ? basic::Vec2{static_cast<float>(notches_[1]) / 120.0f, -static_cast<float>(notches_[0]) / 120.0f}
                                    : basic::Vec2{wheel_[1] / 10.0f, -wheel_[0] / 10.0f};
    if (w && (wheel_moved_ || wheel_notched_) && (by.x != 0.0f || by.y != 0.0f)) {
        Event e = event(*w, EventType::wheel, time);
        e.pos = mouse_.pos;
        e.delta = {by.x + 0.0f, by.y + 0.0f};    // (no -0)
        e.precise = !wheel_notched_ || notches_[0] % 120 != 0 || notches_[1] % 120 != 0;
        e.mods = mods_;
        events_.push_back(e);
    }
    wheel_[0] = wheel_[1] = 0.0f;
    notches_[0] = notches_[1] = 0;
    wheel_moved_ = wheel_notched_ = false;
}

/* (While a button is held every move comes here, wherever the mouse is.) */
void Wayland::mouse(Win &w, EventType type, PointerButton button, std::uint32_t time) {
    if (!w.inside) {
        w.inside = true;
        Event e = event(w, EventType::pointer_enter, time);
        e.pos = mouse_.pos;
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
    e.pos = mouse_.pos;
    e.button = button;
    e.mods = mods_;
    e.pressure = w.buttons ? 1.0f : 0.0f;
    events_.push_back(e);
}

void Wayland::leave(Win &w, std::uint32_t time) {
    // The compositor took it with a button held: to move the window, to drag something.
    if (std::exchange(w.buttons, 0u)) events_.push_back(event(w, EventType::pointer_cancel, time));
    if (std::exchange(w.inside, false)) events_.push_back(event(w, EventType::pointer_leave, time));
}

void Wayland::set_cursor(WindowId window, Cursor cursor) {
    Win *w = find(window);
    if (!w || w->cursor == cursor || lost_) return;
    w->cursor = cursor;
    if (mouse_.part == contents && mouse_.window == window) show_cursor(mouse_, false);
    for (auto &p : pens_)
        if (p->part == contents && p->window == window) show_cursor(*p, true);
}

/* A pen's requests are numbered as the mouse's. */
void Wayland::show_cursor(Pointing &p, bool tool) {
    const Win *w = find(p.window);
    if (!w || !p.proxy || p.part == nowhere) return;
    static_assert(static_cast<int>(wl::pointer::set_cursor) == static_cast<int>(wl::tablet_tool::set_cursor));
    const Cursor cursor = cursor_at(*w, p.part, p.pos);
    if (cursor == Cursor::hidden) {
        x.send(p.proxy, wl::pointer::set_cursor, {p.serial, static_cast<Proxy *>(nullptr), 0, 0});
        return;
    }
    const auto [name, shape] = system_cursor(cursor);
    if (!p.shape && shapes_ && tool)
        p.shape = keep(x.make(shapes_, wl::cursor_shape_manager::get_tablet_tool_v2, wl::cursor_shape_device::interface,
                              {Argument(), p.proxy}));
    if (p.shape) {
        x.send(p.shape, wl::cursor_shape_device::set_shape, {p.serial, shape});
        return;
    }
    if (!x.cursors || !shm_) return;
    const int scale = std::max(1, static_cast<int>(std::ceil(w->scale)));
    auto theme = std::find_if(themes_.begin(), themes_.end(), [scale](const Theme &t) { return t.scale == scale; });
    if (theme == themes_.end()) {
        const char *wanted = std::getenv("XCURSOR_SIZE");
        const int size = wanted ? std::atoi(wanted) : 0;
        theme = themes_.insert(themes_.end(), {scale, x.wl_cursor_theme_load(std::getenv("XCURSOR_THEME"),
                                                                             (size > 0 && size < 512 ? size : 24) * scale, shm_)});
    }
    if (!theme->theme) return;
    wl::ThemeCursor *found = nullptr;
    for (const char *n : {name, "default", "left_ptr"})
        if (!found) found = x.wl_cursor_theme_get_cursor(theme->theme, n);
    if (!found || found->count == 0) return;
    wl::CursorImage *image = found->images[0];
    Proxy *buffer = x.wl_cursor_image_get_buffer(image);
    if (!buffer) return;
    if (!p.image)
        p.image = listen<&Wayland::ignore>(
            x.make(compositor_, wl::compositor::create_surface, wl::surface::interface, {Argument()}));
    // (A theme may lack the size: then it is of another one, whose sides the scale must still divide.)
    const auto s = static_cast<std::uint32_t>(scale);
    const int by = x.wl_proxy_get_version(p.image) >= 3 && image->width % s == 0 && image->height % s == 0 ? scale : 1;
    x.send(p.image, wl::surface::attach, {buffer, 0, 0});
    if (x.wl_proxy_get_version(p.image) >= 3) x.send(p.image, wl::surface::set_buffer_scale, {by});
    x.send(p.image, wl::surface::damage, {0, 0, 0x7FFFFFFF, 0x7FFFFFFF});
    x.send(p.image, wl::surface::commit);
    x.send(p.proxy, wl::pointer::set_cursor,
           {p.serial, p.image, static_cast<int>(image->hot_x) / by, static_cast<int>(image->hot_y) / by});
}

// ---- touch and pens ----

void Wayland::touch_event(Proxy *, std::uint32_t event_, Argument *a) {
    auto tell = [&](const Finger &f, EventType type, std::uint32_t time) {
        Win *w = find(f.window);
        if (!w) return;
        Event e = event(*w, type, time);
        e.pos = f.pos;
        e.pointer = f.pointer;
        e.kind = PointerKind::touch;
        e.mods = mods_;
        e.pressure = type == EventType::pointer_down || type == EventType::pointer_move ? 1.0f : 0.0f;
        if (type == EventType::pointer_down || type == EventType::pointer_up) e.button = PointerButton::left;
        events_.push_back(e);
    };
    auto finger = [&](std::int32_t id) {
        return std::find_if(fingers_.begin(), fingers_.end(), [id](const Finger &f) { return f.touch == id; });
    };
    switch (event_) {
    case wl::touch::down: {
        serial_ = a[0].u;
        const Place at = find_surface(a[2].o);
        const basic::Vec2 pos{a[4].fixed(), a[5].fixed()};
        if (!at.window) break;
        if (at.part != contents) {
            press_frame(*at.window, at.part, pos, a[0].u, false);
            if (const Button pushed = std::exchange(pushed_, no_button); pushed != no_button) push(*at.window, pushed);
            break;
        }
        if (auto old = finger(a[3].i); old != fingers_.end()) fingers_.erase(old);
        fingers_.push_back({a[3].i, next_pointer_++, at.window->id, pos});
        tell(fingers_.back(), EventType::pointer_down, a[1].u);
        break;
    }
    case wl::touch::up:
        if (auto f = finger(a[2].i); f != fingers_.end()) {
            tell(*f, EventType::pointer_up, a[1].u);
            fingers_.erase(f);
        }
        break;
    case wl::touch::motion:
        if (auto f = finger(a[1].i); f != fingers_.end()) {
            f->pos = {a[2].fixed(), a[3].fixed()};
            tell(*f, EventType::pointer_move, a[0].u);
        }
        break;
    case wl::touch::cancel:
        for (const Finger &f : fingers_) tell(f, EventType::pointer_cancel, 0);
        fingers_.clear();
        break;
    default:
        break;
    }
}

void Wayland::tablets_event(Proxy *, std::uint32_t event_, Argument *a) {
    if (event_ == wl::tablet_seat::tablet_added) listen<&Wayland::tablet_event>(a[0].o);
    if (event_ == wl::tablet_seat::pad_added) listen<&Wayland::pad_event>(a[0].o);
    if (event_ != wl::tablet_seat::tool_added) return;
    pens_.push_back(std::make_unique<Pen>());
    pens_.back()->proxy = listen<&Wayland::tool_event>(a[0].o);
}
void Wayland::tablet_event(Proxy *tablet, std::uint32_t event_, Argument *) {
    if (event_ == wl::tablet::removed) drop(tablet, wl::tablet::destroy);
}
/* (Its groups, rings and strips stay until the end.) */
void Wayland::pad_event(Proxy *pad, std::uint32_t event_, Argument *a) {
    if (event_ == wl::tablet_pad::group) listen<&Wayland::group_event>(a[0].o);
    if (event_ == wl::tablet_pad::removed) drop(pad, wl::tablet_pad::destroy);
}
void Wayland::group_event(Proxy *, std::uint32_t event_, Argument *a) {
    if (event_ == wl::pad_group::ring || event_ == wl::pad_group::strip) listen<&Wayland::ignore>(a[0].o);
}

void Wayland::tool_event(Proxy *tool, std::uint32_t event_, Argument *a) {
    auto found = std::find_if(pens_.begin(), pens_.end(), [&](const auto &p) { return p->proxy == tool; });
    if (found == pens_.end()) return;
    Pen &p = **found;
    switch (event_) {
    case wl::tablet_tool::proximity_in: {
        const Place at = find_surface(a[2].o);
        p.serial = a[0].u;
        p.part = at.part;
        p.window = at.window ? at.window->id : 0;
        p.came = at.window != nullptr;
        break;
    }
    case wl::tablet_tool::proximity_out: p.went = true; break;
    case wl::tablet_tool::down:
        serial_ = a[0].u;
        p.pressed.emplace_back(PointerButton::left, true);
        break;
    case wl::tablet_tool::up: p.pressed.emplace_back(PointerButton::left, false); break;
    case wl::tablet_tool::motion:
        p.pos = {a[0].fixed(), a[1].fixed()};
        p.moved = true;
        break;
    case wl::tablet_tool::pressure:
        p.pressure = static_cast<float>(a[0].u) / 65535.0f;
        p.moved = true;
        break;
    case wl::tablet_tool::button:
        if (a[1].u == 0x14B || a[1].u == 0x14C)    // on the pen: the lower, the upper
            p.pressed.emplace_back(a[1].u == 0x14B ? PointerButton::right : PointerButton::middle, a[2].u != 0);
        break;
    case wl::tablet_tool::frame: pen_frame(p, a[0].u); break;
    case wl::tablet_tool::removed:
        p.went = true;
        pen_frame(p, 0);
        drop(p.shape, wl::cursor_shape_device::destroy);
        drop(p.image, wl::surface::destroy);
        drop(p.proxy, wl::tablet_tool::destroy);
        pens_.erase(found);
        break;
    default:
        break;
    }
}

/* What a pen did at one moment. */
void Wayland::pen_frame(Pen &p, std::uint32_t time) {
    Win *w = p.part == nowhere ? nullptr : find(p.window);
    auto pressed = std::exchange(p.pressed, {});
    const bool moved = std::exchange(p.moved, false), went = std::exchange(p.went, false);
    if (std::exchange(p.came, false)) show_cursor(p, true);
    if (w && p.part != contents) {
        for (const auto &[button, down] : pressed) {
            if (!down || button != PointerButton::left) continue;
            press_frame(*w, p.part, p.pos, serial_, false);
            if (const Button pushed = std::exchange(pushed_, no_button); pushed != no_button) push(*w, pushed);
        }
    } else if (w) {
        if (p.pointer == 0) p.pointer = next_pointer_++;
        auto tell = [&](EventType type, PointerButton button) {
            Event e = event(*w, type, time);
            e.pos = p.pos;
            e.pointer = p.pointer;
            e.kind = PointerKind::pen;
            e.mods = mods_;
            e.button = button;
            e.pressure = p.down || type == EventType::pointer_down ? p.pressure : 0.0f;
            events_.push_back(e);
        };
        if (moved && std::none_of(pressed.begin(), pressed.end(), [](const auto &i) { return i.second; }))
            tell(EventType::pointer_move, PointerButton::none);
        for (const auto &[button, down] : pressed) {
            if (button == PointerButton::left) p.down = down;
            tell(down ? EventType::pointer_down : EventType::pointer_up, button);
        }
        if (went) {
            if (std::exchange(p.down, false)) tell(EventType::pointer_cancel, PointerButton::none);
            tell(EventType::pointer_leave, PointerButton::none);
            p.pointer = 0;
        }
    }
    if (went) p.part = nowhere;
}

// ---- keys and text ----

void Wayland::focus(Win &w, bool in) {
    if (w.focused == in) return;
    w.focused = in;
    repeating_ = 0;
    if (compose_) x.xkb_compose_state_reset(compose_);
    events_.push_back(event(w, in ? EventType::window_focus : EventType::window_blur));
}

void Wayland::keyboard_event(Proxy *, std::uint32_t event_, Argument *a) {
    Win *w = has_keys_ ? find(keys_to_) : nullptr;
    switch (event_) {
    case wl::keyboard::keymap:
        if (a[0].u == 1) read_keymap(a[1].i, a[2].u);
        close(a[1].i);
        break;
    case wl::keyboard::enter:
        w = find_surface(a[1].o).window;
        if (!w) break;
        has_keys_ = true;
        keys_to_ = w->id;
        focus(*w, true);
        break;
    case wl::keyboard::leave:
        has_keys_ = false;
        if (w) focus(*w, false);
        break;
    case wl::keyboard::key:
        if (a[3].u == 1) serial_ = a[0].u;
        if (w && a[3].u <= 1) key(*w, a[2].u, a[3].u == 1, false, a[1].u);
        break;
    case wl::keyboard::modifiers:
        if (!keys_) break;
        x.xkb_state_update_mask(keys_, a[1].u, a[2].u, a[3].u, 0, 0, a[4].u);
        mods_ = mod_none;
        for (const auto &[name, mod] : modifier_names)
            if (x.xkb_state_mod_name_is_active(keys_, name, 8) > 0) mods_ = static_cast<std::uint16_t>(mods_ | mod);
        break;
    case wl::keyboard::repeat_info:
        repeat_rate_ = a[0].i;
        repeat_delay_ = a[1].i;
        if (repeat_rate_ <= 0) repeating_ = 0;
        break;
    default:
        break;
    }
}

void Wayland::read_keymap(int file, std::uint32_t size) {
    if (!x.xkb || size == 0) return;
    void *memory = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0);
    if (memory == MAP_FAILED) return;
    // (It should end with a 0, but nobody sees to that.)
    const std::string text(static_cast<const char *>(memory), strnlen(static_cast<const char *>(memory), size));
    munmap(memory, size);
    if (!xkb_ && (xkb_ = x.xkb_context_new(0))) {
        const char *locale = nullptr;
        for (const char *name : {"LC_ALL", "LC_CTYPE", "LANG"})
            if (const char *v = std::getenv(name); v && *v && !locale) locale = v;
        // Accents by dead keys, and the compose key.
        if (wl::ComposeTable *table = x.xkb_compose_table_new_from_locale(xkb_, locale ? locale : "C", 0)) {
            compose_ = x.xkb_compose_state_new(table, 0);
            x.xkb_compose_table_unref(table);
        }
    }
    wl::XkbKeymap *map = xkb_ ? x.xkb_keymap_new_from_string(xkb_, text.c_str(), 1, 0) : nullptr;
    wl::XkbState *state = map ? x.xkb_state_new(map) : nullptr;
    if (!state) {
        if (map) x.xkb_keymap_unref(map);
        return;
    }
    if (keys_) x.xkb_state_unref(keys_);
    if (keymap_) x.xkb_keymap_unref(keymap_);
    keymap_ = map;
    keys_ = state;
    mods_ = mod_none;
    repeating_ = 0;
}

void Wayland::key(Win &w, std::uint32_t code, bool down, bool repeat, std::uint32_t time) {
    const std::uint32_t mapped = code + 8;    // (as keymaps have them)
    Event out = event(w, down ? EventType::key_down : EventType::key_up, time);
    out.key = key_of(code);
    if (keys_) {
        const std::uint32_t *symbols = nullptr;
        const std::uint32_t layout = x.xkb_state_key_get_layout(keys_, mapped);
        if (layout != ~0u && x.xkb_keymap_key_get_syms_by_level(keymap_, mapped, layout, 0, &symbols) == 1)
            if (const char32_t c = x.xkb_keysym_to_utf32(symbols[0]); c >= 0x20 && c != 0x7F) out.codepoint = c;
    }
    const std::uint16_t own = modifier_of(out.key);
    out.mods = static_cast<std::uint16_t>(down ? mods_ | own : mods_ & ~own);
    out.repeat = repeat;
    events_.push_back(std::move(out));
    if (!down) {
        if (repeating_ == code) repeating_ = 0;
        return;
    }
    // The compositor leaves the repeating to us.
    if (!repeat && keymap_ && repeat_rate_ > 0 && x.xkb_keymap_key_repeats(keymap_, mapped)) {
        repeating_ = code;
        repeat_at_ = now() + repeat_delay_ * 0.001;
    }
    if (!w.text_input || !keys_) return;
    std::string text = text_of(mapped);
    // Enter, Backspace, Ctrl+A and so on are keys, not text.
    if (text.empty() || static_cast<unsigned char>(text[0]) < 0x20 || text[0] == 0x7F) return;
    if (mods_ & (mod_ctrl | mod_alt | mod_super)) return;
    end_composition(w);
    Event e = event(w, EventType::text, time);
    e.text = std::move(text);
    events_.push_back(std::move(e));
}

std::string Wayland::text_of(std::uint32_t mapped) {
    std::string text(64, '\0');
    auto fill = [&](auto &&get) {
        int n = get();
        if (n >= static_cast<int>(text.size())) {
            text.resize(static_cast<std::size_t>(n) + 1);
            n = get();
        }
        text.resize(static_cast<std::size_t>(std::max(n, 0)));
        return text;
    };
    if (compose_ && x.xkb_compose_state_feed(compose_, x.xkb_state_key_get_one_sym(keys_, mapped)) == 1) {
        const int status = x.xkb_compose_state_get_status(compose_);
        if (status == 1) return {};    // more to come
        if (status == 2) {
            fill([&] { return x.xkb_compose_state_get_utf8(compose_, text.data(), text.size()); });
            x.xkb_compose_state_reset(compose_);
            return text;
        }
        if (status == 3) {
            x.xkb_compose_state_reset(compose_);
            return {};
        }
    }
    return fill([&] { return x.xkb_state_key_get_utf8(keys_, mapped, text.data(), text.size()); });
}

/* The held key again, as often as it was due, but not all at once after a long pause. */
void Wayland::repeat_key() {
    const double at = now();
    Win *w = has_keys_ ? find(keys_to_) : nullptr;
    if (!repeating_ || !w || repeat_rate_ <= 0 || lost_) return;
    if (at - repeat_at_ > 0.25) repeat_at_ = at;
    for (; repeating_ && repeat_at_ <= at; repeat_at_ += 1.0 / repeat_rate_) key(*w, repeating_, true, true, 0);
}

void Wayland::end_composition(Win &w) {
    if (std::exchange(w.composing, false)) events_.push_back(event(w, EventType::composition));
}

/* Tells the input method of the text field, if it is at this window. */
void Wayland::ask_input_method(Win &w, bool enable) {
    if (!text_ || !has_text_ || text_to_ != w.id || lost_) return;
    // (A password is typed without one.)
    if (!w.text_input || w.text_kind == TextInputKind::password) return;
    if (enable) {
        x.send(text_, wl::text_input::enable);
        const TextInputKind k = w.text_kind;
        const std::uint32_t purpose = k == TextInputKind::number ? 3 : k == TextInputKind::url ? 5 : k == TextInputKind::email ? 6 : 0;
        x.send(text_, wl::text_input::set_content_type, {std::uint32_t{k == TextInputKind::multiline ? 0x200u : 0u}, purpose});
    }
    x.send(text_, wl::text_input::set_cursor_rectangle,
           {whole(w.caret.x), whole(w.caret.y), std::max(1, whole(w.caret.w)), std::max(1, whole(w.caret.h))});
    x.send(text_, wl::text_input::commit);
}

void Wayland::text_event(Proxy *, std::uint32_t event_, Argument *a) {
    Win *w = has_text_ ? find(text_to_) : nullptr;
    switch (event_) {
    case wl::text_input::enter:
        w = find_surface(a[0].o).window;
        if (!w) break;
        has_text_ = true;
        text_to_ = w->id;
        ask_input_method(*w, true);
        break;
    case wl::text_input::leave:
        if (w) {
            end_composition(*w);
            x.send(text_, wl::text_input::disable);
            x.send(text_, wl::text_input::commit);
        }
        has_text_ = false;
        next_text_.clear();
        next_composition_.clear();
        break;
    case wl::text_input::preedit_string:
        next_composition_ = a[0].s ? a[0].s : "";
        next_begin_ = a[1].i;
        next_end_ = a[2].i;
        break;
    case wl::text_input::commit_string:
        next_text_ = a[0].s ? a[0].s : "";
        break;
    case wl::text_input::done: {    // all of it at once
        const std::string text = std::exchange(next_text_, {}), composed = std::exchange(next_composition_, {});
        if (!w || !w->text_input) break;
        if (!text.empty()) {
            end_composition(*w);
            Event e = event(*w, EventType::text);
            e.text = text;
            events_.push_back(std::move(e));
        }
        if (composed.empty()) {
            end_composition(*w);
            break;
        }
        Event e = event(*w, EventType::composition);
        // The cursor, or from it to the end of the part being converted. (-1: none to show.)
        const int begin = std::min(next_begin_, next_end_), end = std::max(next_begin_, next_end_);
        e.cursor = characters(composed, begin < 0 ? static_cast<int>(composed.size()) : begin);
        if (begin >= 0) e.selection_length = characters(composed, end) - e.cursor;
        e.text = composed;
        w->composing = true;
        events_.push_back(std::move(e));
        break;
    }
    default:    // (It is never told the text around the caret, so there is none to delete.)
        break;
    }
}

void Wayland::start_text_input(WindowId window, TextInputKind kind, basic::Rect caret) {
    Win *w = find(window);
    if (!w) return;
    const bool moved = caret.x != w->caret.x || caret.y != w->caret.y || caret.w != w->caret.w || caret.h != w->caret.h;
    w->caret = caret;
    if (!w->text_input || w->text_kind != kind) {
        stop_text_input(window);
        w->text_input = true;
        w->text_kind = kind;
        if (compose_) x.xkb_compose_state_reset(compose_);
        ask_input_method(*w, true);
    } else if (moved) {
        ask_input_method(*w, false);
    }
}

void Wayland::stop_text_input(WindowId window) {
    Win *w = find(window);
    if (!w || !w->text_input) return;
    w->text_input = false;
    w->composing = false;
    if (!text_ || !has_text_ || text_to_ != window || w->text_kind == TextInputKind::password || lost_) return;
    x.send(text_, wl::text_input::disable);
    x.send(text_, wl::text_input::commit);
}

// ---- the clipboard, and files dragged over a window ----

Wayland::Offer *Wayland::find_offer(const Proxy *proxy) {
    if (!proxy) return nullptr;
    for (Offer &o : offers_)
        if (o.proxy == proxy) return &o;
    return selection_.proxy == proxy ? &selection_ : drag_.proxy == proxy ? &drag_ : nullptr;
}

void Wayland::offer_event(Proxy *offer, std::uint32_t event_, Argument *a) {
    Offer *o = find_offer(offer);
    if (o && event_ == wl::data_offer::offer) o->kinds.emplace_back(a[0].s);
    if (o && event_ == wl::data_offer::action) o->action = a[0].u;
    for (Coming &c : coming_)    // (it was let go of already)
        if (c.drop.proxy == offer && event_ == wl::data_offer::action) c.drop.action = a[0].u;
}

void Wayland::device_event(Proxy *, std::uint32_t event_, Argument *a) {
    auto claim = [&](Proxy *proxy) {
        Offer out;
        auto o = std::find_if(offers_.begin(), offers_.end(), [&](const Offer &i) { return i.proxy == proxy; });
        if (o != offers_.end()) {
            out = std::move(*o);
            offers_.erase(o);
        }
        return out;
    };
    auto tell = [&](EventType type) {
        Win *w = drag_.proxy ? find(drag_window_) : nullptr;
        if (!w) return;
        Event e = event(*w, type);
        e.pos = drag_pos_;
        events_.push_back(e);
    };
    switch (event_) {
    case wl::data_device::data_offer: {
        Offer o;
        o.proxy = listen<&Wayland::offer_event>(a[0].o);
        offers_.push_back(std::move(o));
        break;
    }
    case wl::data_device::selection:
        drop_offer(selection_);
        if (a[0].o) selection_ = claim(a[0].o);
        break;
    case wl::data_device::enter: {
        drop_offer(drag_);
        if (!a[4].o) break;
        Offer o = claim(a[4].o);
        const Place at = find_surface(a[1].o);
        const bool wanted = at.window && at.part == contents && o.has(files_kind);
        if (!o.proxy) break;
        x.send(o.proxy, wl::data_offer::accept, {a[0].u, wanted ? files_kind : static_cast<const char *>(nullptr)});
        if (!wanted) {
            drop_offer(o);
            break;
        }
        if (x.wl_proxy_get_version(o.proxy) >= 3)    // a copy
            x.send(o.proxy, wl::data_offer::set_actions, {std::uint32_t{1}, std::uint32_t{1}});
        drag_ = std::move(o);
        drag_window_ = at.window->id;
        drag_pos_ = {a[2].fixed(), a[3].fixed()};
        tell(EventType::files_over);
        break;
    }
    case wl::data_device::motion:
        drag_pos_ = {a[1].fixed(), a[2].fixed()};
        tell(EventType::files_over);
        break;
    case wl::data_device::leave:
        tell(EventType::files_leave);
        drop_offer(drag_);
        break;
    case wl::data_device::drop: {
        if (!drag_.proxy) break;
        Coming c;
        c.what = EventType::files_drop;
        c.window = drag_window_;
        c.pos = drag_pos_;
        c.drop = std::exchange(drag_, {});
        const Offer from = c.drop;
        receive(from, files_kind, std::move(c));
        break;
    }
    default:
        break;
    }
}

/* Asks another program for what it offers. */
void Wayland::receive(const Offer &offer, const char *kind, Coming coming) {
    int ends[2];
    if (lost_ || pipe2(ends, O_CLOEXEC) != 0) return came(coming);
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    x.send(offer.proxy, wl::data_offer::receive, {kind, wl::Fd{ends[1]}});
    x.wl_display_flush(display_);
    close(ends[1]);
    coming.file = ends[0];
    coming_.push_back(std::move(coming));
}

void Wayland::came(Coming &c) {
    EventType what = c.what;
    if (what == EventType::clipboard_text) std::erase(c.data, '\r');
    if (what == EventType::files_drop) {
        c.data = paths_of(c.data);
        if (c.data.empty()) what = EventType::files_leave;
        // (To finish without an action is an error.)
        if (c.drop.proxy && c.drop.action != 0 && x.wl_proxy_get_version(c.drop.proxy) >= 3)
            x.send(c.drop.proxy, wl::data_offer::finish);
        drop_offer(c.drop);
    }
    Win *w = find(c.window);
    if (!w) return;
    Event e = event(*w, what);
    e.pos = c.pos;
    e.text = std::move(c.data);
    events_.push_back(std::move(e));
}

/* What the pipes have, or take, now. */
void Wayland::move_data() {
    for (std::size_t i = 0; i < coming_.size();) {
        char some[16384];
        const ssize_t n = read(coming_[i].file, some, sizeof some);
        if (n > 0) {
            coming_[i].data.append(some, static_cast<std::size_t>(n));
        } else if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
            ++i;
        } else {
            Coming done = std::move(coming_[i]);
            coming_.erase(coming_.begin() + static_cast<std::ptrdiff_t>(i));
            close(done.file);
            came(done);
        }
    }
    for (std::size_t i = 0; i < going_.size();) {
        Going &g = going_[i];
        const ssize_t n = write_quietly(g.file, g.data->data() + g.at, g.data->size() - g.at);
        if (n > 0) g.at += static_cast<std::size_t>(n);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
            ++i;
        } else if (n < 0 || g.at == g.data->size()) {
            close(g.file);
            going_.erase(going_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}

/* The program whose text it is gives it to each that asks, as long as it runs. */
void Wayland::own_clipboard(std::string what, bool image) {
    clipboard_ = std::make_shared<const std::string>(std::move(what));
    has_image_ = image;
    owns_ = true;
    if (!data_device_ || lost_) return;    // (for this program itself, at least)
    Proxy *source = listen<&Wayland::source_event>(
        x.make(data_manager_, wl::data_device_manager::create_data_source, wl::data_source::interface, {Argument()}));
    if (image) x.send(source, wl::data_source::offer, {png_kind});
    else
        for (const char *kind : text_kinds) x.send(source, wl::data_source::offer, {kind});
    x.send(data_device_, wl::data_device::set_selection, {source, serial_});
    drop(source_, wl::data_source::destroy);
    source_ = source;
    x.wl_display_flush(display_);
}

void Wayland::source_event(Proxy *source, std::uint32_t event_, Argument *a) {
    if (event_ == wl::data_source::send) {
        const std::string_view kind = a[0].s;
        const bool known = has_image_ ? kind == png_kind : std::find(std::begin(text_kinds), std::end(text_kinds), kind) != std::end(text_kinds);
        if (source != source_ || !known || !clipboard_ || clipboard_->empty()) {
            close(a[1].i);
            return;
        }
        fcntl(a[1].i, F_SETFL, O_NONBLOCK);
        fcntl(a[1].i, F_SETFD, FD_CLOEXEC);
        going_.push_back({a[1].i, clipboard_, 0});
    } else if (event_ == wl::data_source::cancelled && source == source_) {
        drop(source_, wl::data_source::destroy);    // another program has it now
        owns_ = has_image_ = false;
        clipboard_.reset();
    }
}

void Wayland::request_clipboard_text(WindowId window) {
    if (!find(window)) return;
    Coming c;
    c.window = window;
    if (owns_) {
        if (!has_image_) c.data = *clipboard_;
        return came(c);
    }
    for (const char *kind : text_kinds)
        if (selection_.has(kind)) return receive(selection_, kind, std::move(c));
    came(c);
}

bool Wayland::request_clipboard_image(WindowId window) {
    if (!find(window)) return false;
    Coming c;
    c.window = window;
    c.what = EventType::clipboard_image;
    if (owns_) {
        if (has_image_) c.data = *clipboard_;
        came(c);
    } else if (selection_.has(png_kind)) {
        receive(selection_, png_kind, std::move(c));
    } else {
        came(c);
    }
    return true;
}

}  // namespace

std::unique_ptr<WindowSystem> make_wayland() {
    auto system = std::make_unique<Wayland>();
    if (!system->usable()) return nullptr;
    return system;
}

}  // namespace finlet::desktop
