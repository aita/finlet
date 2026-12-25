/*
 * The two backend interfaces. A program gives Finlet one of each; Finlet calls
 * them on the thread that runs its frame, never from another one.
 *
 * - Renderer: draws a Frame (see draw.hpp for what drawing it means).
 * - Platform: what Finlet asks of the system beside input: the clipboard, the
 *   cursor's shape, text input for input methods, windows, and a few services.
 *   Input itself goes the other way: the platform side pushes Events into
 *   Finlet (input.hpp), including the answers to requests that a platform may
 *   only answer later (the clipboard's text in a browser).
 *
 * Neither interface names a graphics API or a windowing library: those live in
 * the backends (backends/, a game engine's adapter).
 */
#ifndef FINLET_BACKEND_HPP
#define FINLET_BACKEND_HPP

#include <string>
#include <string_view>

#include "finlet/draw.hpp"
#include "finlet/types.hpp"

namespace finlet {

class Renderer {
public:
    virtual ~Renderer() = default;
    /* Draws one frame: its texture requests first, then each window's lists. */
    virtual void render(const Frame &frame) = 0;
};

enum class Cursor : std::uint8_t {
    arrow, text, pointer, crosshair, move, not_allowed, wait, progress,
    resize_ew, resize_ns, resize_nwse, resize_nesw,
    hidden,
};

/* What a platform can do with windows. */
struct PlatformCapabilities {
    /* Real windows beside the main one (tool windows, torn-off panels). Without,
       Finlet draws its popups inside the window they belong to (a game in full
       screen, a browser canvas). */
    bool windows = false;
    /* Popup windows (menus, tooltips) placed relative to their parent; true on
       Wayland too, where top-level windows cannot be placed. */
    bool popup_windows = false;
    /* Top-level windows placed at a position on the screen (not on Wayland). */
    bool position_windows = false;
};

/* A window Finlet asks the platform for. */
struct WindowDesc {
    std::string title{};
    /* Logical pixels. With a parent: relative to the parent's top-left corner
       (always for popups). Without: on the screen, honoured only when
       position_windows; otherwise only the size is. */
    basic::Rect rect{};
    WindowId parent = 0;        // kept above its parent; closed with it
    bool popup = false;         // a menu or tooltip: no decoration, no taskbar entry, focus kept by the parent
    bool decorated = true;      // a title bar and border (ignored for popups)
    bool resizable = true;
    bool tool = false;          // of its parent, the main window too: stays above it, no taskbar entry
};

/* What a text field asks of the input method and the on-screen keyboard. */
enum class TextInputKind : std::uint8_t { text, multiline, number, email, url, password };

/* A picture for the clipboard, as the two files that programs ask for. */
struct ClipboardImage {
    std::string_view png;
    std::string_view bmp;    // opaque, 24 bits a pixel, with a header of 40 bytes after the file's 14
};

class Platform {
public:
    virtual ~Platform() = default;

    virtual PlatformCapabilities capabilities() const = 0;

    /* Asks for the clipboard's text; the platform answers with a clipboard_text
       event for `window`, at once or later (a browser asks the user first). */
    virtual void request_clipboard_text(WindowId window) = 0;
    virtual void set_clipboard_text(std::string_view text) = 0;

    /* The same for pictures: a clipboard_image event is the answer. False when the platform has
       none, and no answer will come. */
    virtual bool request_clipboard_image(WindowId window) {
        (void)window;
        return false;
    }
    virtual bool set_clipboard_image(const ClipboardImage &image) {
        (void)image;
        return false;
    }

    virtual void set_cursor(WindowId window, Cursor cursor) = 0;

    /* Starts or restarts text input in a window: the platform sends text and
       composition events, shows an on-screen keyboard where there is one, and
       places the input method's window near `caret` (logical pixels in the
       window). Called again as the caret moves. */
    virtual void start_text_input(WindowId window, TextInputKind kind, basic::Rect caret) = 0;
    virtual void stop_text_input(WindowId window) = 0;

    /* The part of the screen a window's popups may use (the screen without
       taskbars), in logical pixels relative to that window; the window's own
       rectangle when the platform cannot tell. */
    virtual basic::Rect work_area(WindowId window) = 0;

    /* Turns a point of one window (logical pixels) into the same place of the screen in another
       one's; false, and `at` as it was, when the platform cannot tell. */
    virtual bool map_point(WindowId from, WindowId to, basic::Vec2 &at) {
        (void)at;
        return from == to;
    }

    /* A new window; 0 when it could not be made. Called only when the
       capabilities allow that kind. The Renderer draws it from the next frame on. */
    virtual WindowId create_window(const WindowDesc &desc) = 0;
    virtual void destroy_window(WindowId window) = 0;
    /* Moves and resizes a window (the position as in WindowDesc::rect). */
    virtual void set_window_rect(WindowId window, basic::Rect rect) = 0;
    virtual void set_window_title(WindowId window, std::string_view title) = 0;
    virtual void focus_window(WindowId window) = 0;

    /* Opens a link in the user's browser or mail program; false when it could not, and for what
       is_link does not take. */
    virtual bool open_url(std::string_view url) = 0;
    /* Wakes a loop that waits for events (an editor idle until input), so that
       Finlet runs a frame: an animation started, an answer arrived. */
    virtual void wake() = 0;
};

/* Whether that is a link to give to the system: http, https or mailto. Anything else might run a
   program. */
bool is_link(std::string_view url) noexcept;

}  // namespace finlet

#endif
