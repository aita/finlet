/*
 * App: a program of its own with Finlet's user interface. It has the windows (window.hpp), the
 * renderer (renderers.hpp) and the Ui, and runs them together.
 *
 *     finlet::App app;
 *     if (!app.open({.title = "Hello", .rect = {0, 0, 800, 600}})) return 1;
 *     auto &root = finlet::make<finlet::Root>(app.ui());    // (samples/hello.cpp)
 *     root.show();
 *     while (app.step()) {}
 *
 * It sleeps while nothing happens. `animate` keeps the frames coming.
 */
#ifndef FINLET_APP_HPP
#define FINLET_APP_HPP

#include <memory>

#include "finlet/renderers.hpp"
#include "finlet/ui.hpp"
#include "finlet/window.hpp"

namespace finlet {

class AppDelegate {
public:
    virtual ~AppDelegate() = default;
    /* The user asked to close a window. True: the program decides, and closes it itself (or
       not). By default it closes, and with the main window the App ends. */
    virtual bool close_requested(WindowId) { return false; }
    /* A window is gone (it, or the one it belongs to, was closed). */
    virtual void window_closed(WindowId) {}
    /* The user turned from a window to another one, or to another program. */
    virtual void window_left(WindowId) {}
    /* Every event that the Ui did not take. */
    virtual void event(const Event &) {}
    /* Before a frame is laid out and drawn. */
    virtual void frame(double) {}
};

class App : public WindowHost {
public:
    App();
    ~App();
    App(const App &) = delete;
    App &operator=(const App &) = delete;

    /* Opens the main window (0), with a renderer, the system's fonts and Finlet's theme. False when this system
       has no windows, or no renderer works. The delegate, or null, must outlive the App. */
    bool open(const WindowDesc &main, RendererKind renderer = RendererKind::automatic, AppDelegate *delegate = nullptr);
    bool is_open() const noexcept { return renderer_ != nullptr && !ended_; }

    /* Another window, or 0. Its roots are shown with Router::add_root(root, window). One with
       a parent stays above it and is closed with it. */
    WindowId open_window(const WindowDesc &desc) override;
    /* Closes a window; the main one ends the App. (At the end of the step.) */
    void close_window(WindowId window) override;

    /* Waits for something to happen, at most `wait` seconds (below 0: no limit), handles it and
       draws a frame. False when the App has ended. */
    bool step(double wait = -1.0);
    /* The program's theme (theme.hpp), whose panels' colour is then the background. (After `open`.) */
    void use_theme(ThemeRef theme);
    /* What the windows show where nothing is drawn. (After `open`.) */
    void set_background(Color c) noexcept;
    /* The next step does not wait. */
    void animate() noexcept { animating_ = true; }
    /* Ends it: `step` returns false. */
    void quit() noexcept { ended_ = true; }
    double now() const { return system_ ? system_->now() : 0.0; }

    Ui &ui() noexcept { return *ui_; }
    /* Null before `open`. */
    WindowSystem *system() noexcept { return system_.get(); }
    WindowRenderer *renderer() noexcept { return renderer_.get(); }

private:
    void add_window(WindowId window, WindowId parent);
    void close_now(WindowId window);
    void handle_events();
    void draw();
    void end();

    struct Open {
        WindowId id = 0;
        WindowId parent = 0;
        bool closing = false;
    };
    AppDelegate *delegate_ = nullptr;
    std::unique_ptr<WindowSystem> system_;
    std::unique_ptr<Ui> ui_;
    std::unique_ptr<WindowRenderer> renderer_;
    RendererKind kind_ = RendererKind::automatic;
    Vector<Open> windows_;
    bool animating_ = false;
    bool ended_ = false;
    bool drawing_ = false;
};

}  // namespace finlet

#endif
