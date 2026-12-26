/*
 * Ui: everything a user interface has, put together. A control tree, its router, its fonts
 * and pictures, and the windows they are shown in.
 *
 *     finlet::Ui ui(&platform);
 *     ui.set_window(0, size, scale);
 *     ui.router().add_root(root);
 *     while (running) {
 *         for (each event) ui.handle(event);
 *         renderer.render(ui.frame(now));
 *     }
 *
 * It keeps the pointer's shape, text input and the clipboard going through the Platform (or
 * without one, for a test or an engine that does them itself). finlet::App (app.hpp) also has the
 * windows and the renderer.
 */
#ifndef FINLET_UI_HPP
#define FINLET_UI_HPP

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "finlet/backend.hpp"
#include "finlet/bitmap.hpp"
#include "finlet/control.hpp"
#include "finlet/draw.hpp"
#include "finlet/input.hpp"
#include "finlet/memory.hpp"
#include "finlet/motion.hpp"
#include "finlet/paint.hpp"
#include "finlet/router.hpp"
#include "finlet/style.hpp"
#include "finlet/text.hpp"

namespace finlet {

/* Makes and ends the windows that a Ui opens itself, in place of its Platform: App, whose
   renderer is told of them. */
class WindowHost {
public:
    virtual ~WindowHost() = default;
    virtual WindowId open_window(const WindowDesc &desc) = 0;
    virtual void close_window(WindowId window) = 0;
};

/* What popups.hpp keeps for a Ui, and is told. */
class Popups {
public:
    virtual ~Popups() = default;
    virtual void frame() = 0;                          // before the frame is laid out
    virtual void window_left(WindowId window) = 0;     // the user turned from it
    virtual void window_closed(WindowId window) = 0;   // it was forgotten
};

class Ui {
public:
    /* The platform must outlive it. */
    explicit Ui(Platform *platform = nullptr, StylesRef styles = make_styles());
    Ui(const Ui &) = delete;
    Ui &operator=(const Ui &) = delete;
    ~Ui();

    Tree &tree() noexcept { return tree_; }
    Router &router() noexcept { return router_; }
    Fonts &fonts() noexcept { return fonts_; }
    /* A font by its family's name, or 0. "bold", "italic", "bold italic" and "monospace" are the system's,
       in an App, unless the program names its own (Fonts::set_family). */
    FontId font_family(std::string_view name);
    /* Asked once for each name that is not known: it adds the font, or gives 0. */
    void set_font_loader(std::function<FontId(std::string_view)> loader) { font_loader_ = std::move(loader); }
    Textures &textures() noexcept { return *textures_; }
    /* For what may outlive the Ui, and gives a texture back. */
    std::weak_ptr<Textures> textures_ref() const noexcept { return textures_; }
    Styles &styles() noexcept { return *tree_.styles(); }
    Platform *platform() const noexcept { return platform_; }

    // ---- windows ----
    /* A window to draw, or its new size and scale. */
    void set_window(WindowId window, Vec2 size, float scale);
    /* One that is minimised or covered is left out of the frames. */
    void set_window_shown(WindowId window, bool shown) noexcept;
    /* During `frame` (from a draw, or a Platform's answer): at its end, and the frame is
       without the window. */
    void forget_window(WindowId window);
    bool has_window(WindowId window) const noexcept { return find(window) != nullptr; }
    Vec2 window_size(WindowId window) const noexcept;
    float window_scale(WindowId window) const noexcept;

    /* A new window with its renderer drawing it, or 0; and its end. For popups. */
    void set_window_host(WindowHost *host) noexcept { host_ = host; }
    WindowId open_window(const WindowDesc &desc);
    void close_window(WindowId window);

    // ---- popups ----
    Popups *popups() const noexcept { return popups_.get(); }
    void set_popups(std::unique_ptr<Popups> popups) noexcept { popups_ = std::move(popups); }

    // ---- later ----
    /* Calls `what` in the first frame that is `seconds` after the next one (or after this one,
       from inside `frame`). Never 0. */
    std::uint64_t after(double seconds, std::function<void()> what);
    void cancel_after(std::uint64_t timer) noexcept;
    // ---- motion (motion.hpp) ----
    /* Calls `step` with the way from 0 to 1 before each frame, and `done` after the last. Not again once
       the control is gone. Never 0. */
    std::uint64_t animate(Control &control, const Motion &motion, std::function<void(float)> step,
                          std::function<void()> done = {});
    /* From what the control has now; instead of what moved the same of it before. */
    std::uint64_t animate(Control &control, Moving what, Vec2 to, const Motion &motion = {}, std::function<void()> done = {});
    std::uint64_t animate(Control &control, Moving what, float to, const Motion &motion = {}, std::function<void()> done = {}) {
        return animate(control, what, vec2(to, what == Moving::opacity || what == Moving::scale ? 0.0f : to), motion,
                       std::move(done));
    }
    /* It stays as it is, and `done` is not called. Whether it ran. */
    bool stop_animation(std::uint64_t animation) noexcept;
    /* Off: everything is at its end at once. An App asks the system whether the user wants no motion. */
    bool motion() const noexcept { return motion_; }
    void set_motion(bool on) noexcept {
        motion_ = on;
        tree_.set_motion(on);
    }

    /* When `frame` has something to do though no event came: a timer, or what `animate_after`
       asked for. */
    std::optional<double> next_frame() const noexcept;

    // ---- a frame ----
    /* Input, and a window's changes. Whether the UI took it. */
    bool handle(const Event &event);
    /* Lays out and draws every window. What it returns is good until the next call. */
    const Frame &frame(double now);
    /* The time of the frame, as given to `frame`. */
    double now() const noexcept { return now_; }
    /* Something moves by itself: another frame is wanted. `animating` says so after `frame`, until
       the next one begins. */
    void animate() noexcept { animating_ = true; }
    bool animating() const noexcept { return animating_; }
    /* ... or one in so many seconds. */
    void animate_after(double seconds) noexcept {
        const double at = now_ + (seconds > 0.0 ? seconds : 0.0);
        if (!due_ || at < *due_) due_ = at;
    }
    /* Keeps a delegate whose control is gone until none of its functions can be running. */
    void retire(std::unique_ptr<ControlDelegate> delegate) { retired_.push_back(std::move(delegate)); }
    /* A new renderer needs every texture again. */
    void forget_textures() noexcept;

    // ---- text input and the clipboard ----
    /* A control that text is typed into says so when it gets the focus, and whenever its
       caret moves (`caret` in its own space). It ends when the focus goes elsewhere. */
    void set_text_input(Control &control, TextInputKind kind, Rect caret);
    void stop_text_input(Control &control) noexcept;
    /* The clipboard's text comes to the control, which has the focus, as a
       ControlEventKind::text: later, not in this call. */
    bool paste(Control &control);
    void copy(std::string_view text);
    /* Puts a picture on the clipboard. */
    bool copy_image(const Bitmap &bitmap);
    /* Asks for the clipboard's picture, for a window. `take_image` has it a little later: nothing
       until then; "" when there is none; else a picture file's bytes, for Bitmap::decode. Once. */
    void ask_image(WindowId window = 0);
    std::optional<std::string> take_image() noexcept { return std::exchange(image_, std::nullopt); }

private:
    struct Window {
        WindowId id = 0;
        basic::Vec2 size;
        float scale = 1.0f;
        bool shown = true;
        Cursor cursor = Cursor::arrow;
        bool typing = false;             // as told to the platform
        bool stop_typing = false;        // to be told, also when typing goes on at once
        TextInputKind kind = TextInputKind::text;
        basic::Rect caret;
        std::unique_ptr<DrawList> list;
    };
    struct TextInput {
        ControlId control;
        TextInputKind kind = TextInputKind::text;
        basic::Rect caret;
    };
    Window *find(WindowId window) noexcept;
    const Window *find(WindowId window) const noexcept;
    void tell_platform(Window &window);

    void end_retired();
    void start_timers() noexcept;
    void run_timers();

    struct Timer {
        std::uint64_t id = 0;
        double wait = 0.0;
        std::optional<double> due;
        std::function<void()> what;
    };
    Vector<Timer> timers_;
    struct Run {
        std::uint64_t id = 0;
        ControlId control;
        Motion motion;
        std::optional<double> begin;
        std::optional<Moving> what;
        std::function<void(float)> step;
        std::function<void()> done;
    };
    void run_animations();
    Vector<Run> runs_;
    bool motion_ = true;
    std::uint64_t last_timer_ = 0;
    WindowHost *host_ = nullptr;
    std::unique_ptr<Popups> popups_;

    Platform *platform_;
    Vector<std::unique_ptr<ControlDelegate>> retired_;
    int busy_ = 0;                               // inside `handle` and `frame`
    double now_ = 0.0;
    bool animating_ = false;
    std::optional<double> due_;
    Tree tree_;
    Router router_;
    Fonts fonts_;
    std::function<FontId(std::string_view)> font_loader_;
    Vector<std::string> missing_fonts_;
    std::shared_ptr<Textures> textures_ = std::make_shared<Textures>();
    Vector<std::unique_ptr<Window>> windows_;    // (a frame may add some)
    Vector<WindowId> leaving_;                   // forgotten while `frame` runs
    bool framing_ = false;
    TextInput input_;
    ControlId pasting_;
    std::string clipboard_, clipboard_image_;    // without a platform
    std::optional<std::string> image_; // the answer to `ask_image`
    std::optional<Event> answer_;      // ... to `paste`
    Frame frame_;
};

}  // namespace finlet

#endif
