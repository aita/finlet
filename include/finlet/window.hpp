/*
 * Finlet's windowing library: windows and input on the system's own API, nothing more.
 * It draws nothing; a renderer makes its surface on the handles of `native`.
 *
 *     auto system = finlet::make_window_system();
 *     system->open({.title = "Hello", .rect = {0, 0, 800, 600}});
 *     while (running) {
 *         system->wait(timeout);               // or not, for a program that draws all the time
 *         for (finlet::Event e; system->poll(e);) router.handle(e);
 *         ...
 *     }
 *
 * It is a Platform, so Finlet asks it for the clipboard, cursors, text input and more
 * windows. A program may use it without Finlet's controls.
 *
 * Window 0 is the main one, made by `open`; `create_window` makes the others. All of it
 * runs on the thread that made it, but `wake`, which any thread may call.
 *
 * Systems: Windows (Win32), Linux (X11 and Wayland), and browsers (one window, a canvas; there a
 * program gives its loop to `run`). `make_window_system` gives null on the others for now, and
 * where Linux has neither. It takes X11 where a server answers, which Wayland's desktops have too
 * (XWayland), else Wayland; the environment variable FINLET_WINDOWS=wayland or =x11 decides it.
 */
#ifndef FINLET_WINDOW_HPP
#define FINLET_WINDOW_HPP

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "finlet/backend.hpp"
#include "finlet/input.hpp"
#include "finlet/memory.hpp"
#include "finlet/text.hpp"
#include "finlet/types.hpp"

namespace finlet {

/* A window as the system names it. */
struct NativeWindow {
    enum class Kind : std::uint8_t { none, win32, x11, canvas, wayland };
    Kind kind = Kind::none;
    void *window = nullptr;    // win32: HWND; x11: the Window, a number; wayland: wl_surface *; canvas: null
    void *display = nullptr;   // win32: HINSTANCE; x11: Display *; wayland: wl_display *
};

/* The files a file dialog shows: "Images" and "*.png;*.jpg". */
struct FileFilter {
    std::string_view name;
    std::string_view patterns;
};

struct FileDialog {
    WindowId window = 0;             // the one it belongs to
    enum class Ask : std::uint8_t {
        open,
        open_several,
        save,
        folder,
    };
    Ask ask = Ask::open;
    std::string_view title;          // "": the system's
    std::string_view folder;         // to start in; "": where the user was last
    std::string_view file_name;      // to start with, when saving
    std::string_view extension;      // added to a name without one, when saving: "png"
    std::span<const FileFilter> filters;
};

class WindowSystem : public Platform {
public:
    /* Makes the main window and shows it. `desc.rect` without a position (0, 0): where the
       system wants it, as always on Wayland. Whether it could. */
    virtual bool open(const WindowDesc &desc) = 0;

    /* The next event; false when there is none now. */
    virtual bool poll(Event &out) = 0;
    /* Sleeps until an event comes, `wake` is called or `seconds` went by (below 0: forever).
       Where nothing may sleep (a browser) it returns at once: false when none of that happened
       yet, and there is nothing to do until the next step. */
    virtual bool wait(double seconds) = 0;
    /* The time on the clock of Event::time. */
    virtual double now() const = 0;

    /* Called while the system keeps the program from its loop: the user drags or resizes a
       window on Windows. It handles the events there are and draws a frame. */
    using Frame = void (*)(void *user);
    virtual void set_frame(Frame frame, void *user) = 0;

    /* Where the system has the loop (a browser), this gives it the program's: `step` is called
       before each time that the screen is drawn, until it returns false, and this does not
       return. Elsewhere it does nothing, and returns false. */
    using Step = bool (*)(void *user);
    virtual bool run(Step step, void *user) {
        (void)step;
        (void)user;
        return false;
    }

    /* Logical pixels, and framebuffer pixels to one of them. */
    virtual basic::Vec2 window_size(WindowId window) const = 0;
    virtual float window_scale(WindowId window) const = 0;
    /* Framebuffer pixels. */
    struct Pixels {
        std::uint32_t width = 0, height = 0;
    };
    virtual Pixels framebuffer_size(WindowId window) const = 0;
    /* Whether the user asked the system for no animations. */
    virtual bool reduced_motion() const { return false; }
    /* Whether it is on the screen and not minimised. */
    virtual bool window_shown(WindowId window) const = 0;
    virtual NativeWindow native(WindowId window) const = 0;

    /* Asks the user for files or a folder; it returns when they answered. UTF-8; none when they
       gave up. More than one only for Ask::open_several. */
    virtual Vector<std::string> ask_files(const FileDialog &dialog) = 0;
    std::optional<std::string> ask_file(const FileDialog &dialog) {
        Vector<std::string> all = ask_files(dialog);
        return all.empty() ? std::nullopt : std::optional<std::string>(std::move(all.front()));
    }

    /* A browser cannot wait for that answer, nor see the user's files. There `browse` asks for a
       file or `several` (`accept`: ".png,.jpg", or "" for any) and returns at once. When the user
       has chosen, copies are among the program's own files, `wake` was called, and `browsed` tells
       their paths, one per line, once. `download` gives the user a file of the program's own. Elsewhere they do nothing. */
    virtual bool browse(std::string_view accept, bool several = false) {
        (void)accept;
        (void)several;
        return false;
    }
    virtual std::optional<std::string> browsed() { return std::nullopt; }
    virtual bool download(const std::string &path) {
        (void)path;
        return false;
    }
};

/* The system's, or null where there is none. A program has one at a time. */
std::unique_ptr<WindowSystem> make_window_system();

/* The bytes of the system's font for user interfaces and of the ones that have the characters
   it lacks (Japanese, Chinese, Korean, symbols), best first, for Fonts::add. */
struct SystemFont {
    Vector<std::uint8_t> file;
    int face = 0;
};
Vector<SystemFont> system_ui_fonts();
/* The system's bold, italic or bold italic font for user interfaces, when it has one. */
std::optional<SystemFont> system_styled_font(bool bold, bool italic);
/* The system's font of a kind for code. */
std::optional<SystemFont> system_monospace_font();
/* What draws characters where the system gives no font files (a browser); null elsewhere. */
GlyphSource *system_glyphs();

}  // namespace finlet

#endif
