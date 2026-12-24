/*
 * What Finlet uses of X11's client library, as its binary interface has it: the types and
 * functions are declared here and the libraries are loaded when a program runs. So a build needs
 * no headers of X11, and a program starts on a system without it.
 *
 * libXi (touch, pens, smooth scrolling), libXcursor (the theme's cursors), libXrandr (screens)
 * and libxkbcommon (a key's character) are used where they are.
 */
#ifndef FINLET_WINDOW_XLIB_HPP
#define FINLET_WINDOW_XLIB_HPP

#include <dlfcn.h>

#include <cstdint>

namespace finlet::x11 {

using Id = unsigned long;         // of a window, an atom, a cursor, ...
using Time = unsigned long;       // the server's, in ms
using KeySym = unsigned long;
using Pointer = char *;
struct Display;
struct Visual;
struct InputMethod;     // XIM
struct InputContext;    // XIC

// ---- events ----

enum EventCode {
    key_press = 2, key_release, button_press, button_release, motion_notify, enter_notify, leave_notify, focus_in,
    focus_out, expose = 12, unmap_notify = 18, map_notify, configure_notify = 22, property_notify = 28,
    selection_clear, selection_request, selection_notify, client_message = 33, mapping_notify, generic_event,
};
enum EventMask : long {
    key_press_mask = 1 << 0, key_release_mask = 1 << 1, button_press_mask = 1 << 2, button_release_mask = 1 << 3,
    enter_mask = 1 << 4, leave_mask = 1 << 5, motion_mask = 1 << 6, exposure_mask = 1 << 15,
    structure_mask = 1 << 17, substructure_mask = 1 << 19, substructure_redirect_mask = 1 << 20,
    focus_mask = 1 << 21, property_mask = 1 << 22,
};
enum StateMask : unsigned { shift_mask = 1, control_mask = 4, alt_mask = 8, super_mask = 64 };

struct AnyEvent {
    int type;
    unsigned long serial;
    int send_event;
    Display *display;
    Id window;
};
/* Of a key, a button (`detail`) or a motion. */
struct InputEvent : AnyEvent {
    Id root, subwindow;
    Time time;
    int x, y, x_root, y_root;
    unsigned state;
    unsigned detail;
    int same_screen;
};
struct CrossingEvent : AnyEvent {
    Id root, subwindow;
    Time time;
    int x, y, x_root, y_root;
    int mode, detail;
    int same_screen, focus;
    unsigned state;
};
struct FocusEvent : AnyEvent {
    int mode, detail;
};
struct ExposeEvent : AnyEvent {
    int x, y, width, height, count;
};
struct ConfigureEvent : AnyEvent {    // `window` is the one that selected the event
    Id changed;
    int x, y, width, height, border_width;
    Id above;
    int override_redirect;
};
struct PropertyEvent : AnyEvent {
    Id atom;
    Time time;
    int state;    // 0: a new value
};
struct SelectionClearEvent : AnyEvent {
    Id selection;
    Time time;
};
struct SelectionRequestEvent : AnyEvent {
    Id requestor, selection, target, property;
    Time time;
};
struct SelectionEvent : AnyEvent {    // `window` is the requestor
    Id selection, target, property;
    Time time;
};
struct ClientMessageEvent : AnyEvent {
    Id message_type;
    int format;
    long data[5];
};
struct Cookie {
    int type;
    unsigned long serial;
    int send_event;
    Display *display;
    int extension, evtype;
    unsigned cookie;
    void *data;
};
union XEvent {
    int type;
    AnyEvent any;
    InputEvent input;
    CrossingEvent crossing;
    FocusEvent focus;
    ExposeEvent exposed;
    ConfigureEvent configure;
    PropertyEvent property;
    SelectionClearEvent clear;
    SelectionRequestEvent request;
    SelectionEvent selection;
    ClientMessageEvent message;
    Cookie cookie;
    long pad[24];
    XEvent() : pad{} {}
};
static_assert(sizeof(XEvent) == 24 * sizeof(long));
struct ErrorEvent;
using ErrorHandler = int (*)(Display *, ErrorEvent *);

// ---- windows ----

struct WindowAttributes {    // XSetWindowAttributes
    Id background_pixmap = 0;
    unsigned long background_pixel = 0;
    Id border_pixmap = 0;
    unsigned long border_pixel = 0;
    int bit_gravity = 0, win_gravity = 0, backing_store = 0;
    unsigned long backing_planes = 0, backing_pixel = 0;
    int save_under = 0;
    long event_mask = 0, do_not_propagate_mask = 0;
    int override_redirect = 0;
    Id colormap = 0, cursor = 0;
};
enum AttributeMask : unsigned long {
    with_back_pixmap = 1 << 0, with_bit_gravity = 1 << 4, with_override_redirect = 1 << 9, with_event_mask = 1 << 11,
};
struct SizeHints {
    enum : long { user_position = 1, program_position = 4, program_size = 8, min_size = 16, max_size = 32, gravity = 512 };
    long flags = 0;
    int x = 0, y = 0, width = 0, height = 0, min_width = 0, min_height = 0, max_width = 0, max_height = 0;
    int width_inc = 0, height_inc = 0, aspects[4] = {}, base_width = 0, base_height = 0;
    int win_gravity = 0;
};
struct WmHints {
    long flags = 0;
    int input = 0, initial_state = 0;
    Id icon_pixmap = 0, icon_window = 0;
    int icon_x = 0, icon_y = 0;
    Id icon_mask = 0, window_group = 0;
};
struct Color {
    unsigned long pixel = 0;
    unsigned short red = 0, green = 0, blue = 0;
    char flags = 0, pad = 0;
};

// ---- input methods ----

struct Point {
    short x, y;
};
struct Callback {
    Pointer data;
    void (*call)(InputContext *, Pointer data, Pointer what);
};
struct StartCallback {
    Pointer data;
    int (*call)(InputContext *, Pointer data, Pointer what);
};
struct Text {
    unsigned short length;
    unsigned long *feedback;
    int wide;
    union {
        char *multi_byte;
        wchar_t *wide_char;
    } string;
};
struct PreeditDraw {
    int caret, first, length;
    Text *text;
};
struct PreeditCaret {
    int position, direction, style;
};
struct Styles {
    unsigned short count;
    unsigned long *styles;
};
enum Style : unsigned long { preedit_callbacks = 2, preedit_nothing = 8, preedit_none = 16, status_nothing = 0x400, status_none = 0x800 };
enum Feedback : unsigned long { reverse = 1, highlight = 4 };

// ---- input devices (XInput 2) ----

enum DeviceEventCode { xi_button_press = 4, xi_button_release, xi_motion, xi_touch_begin = 18, xi_touch_update, xi_touch_end };
constexpr int all_masters = 1, all_devices = 0;
constexpr int pointer_emulated = 1 << 16;

struct DeviceEvent {
    int type;
    unsigned long serial;
    int send_event;
    Display *display;
    int extension, evtype;
    Time time;
    int deviceid, sourceid, detail;
    Id root, event, child;
    double root_x, root_y, event_x, event_y;
    int flags;
    struct {
        int length;
        unsigned char *bits;
    } buttons;
    struct {
        int length;
        unsigned char *bits;
        double *values;
    } valuators;
    struct {
        int base, latched, locked, effective;
    } mods;
    struct {
        int base, latched, locked, effective;
    } group;
};
struct AnyClass {
    int type, sourceid;
};
struct ValuatorClass : AnyClass {    // 2
    int number;
    Id label;
    double min, max, value;
    int resolution, mode;
};
struct ScrollClass : AnyClass {      // 3
    int number, scroll_type;    // 1: vertical, 2: horizontal
    double increment;
    int flags;
};
struct TouchClass : AnyClass {       // 8
    int mode, count;            // 1: a touch screen, 2: a touchpad
};
struct DeviceInfo {
    int deviceid;
    char *name;
    int use, attachment, enabled, count;
    AnyClass **classes;
};
struct DeviceMask {
    int deviceid, length;
    unsigned char *bits;
};

struct MonitorInfo {    // XRRMonitorInfo
    Id name;
    int primary, automatic, outputs, x, y, width, height, mm_width, mm_height;
    Id *output;
};

// ---- the functions ----

#define FINLET_XLIB(X)                                                                                             \
    X(int, XInitThreads, ())                                                                                       \
    X(Display *, XOpenDisplay, (const char *))                                                                     \
    X(int, XCloseDisplay, (Display *))                                                                             \
    X(ErrorHandler, XSetErrorHandler, (ErrorHandler))                                                              \
    X(int, XDefaultScreen, (Display *))                                                                            \
    X(Id, XRootWindow, (Display *, int))                                                                           \
    X(int, XDisplayWidth, (Display *, int))                                                                        \
    X(int, XDisplayHeight, (Display *, int))                                                                       \
    X(int, XConnectionNumber, (Display *))                                                                         \
    X(int, XPending, (Display *))                                                                                  \
    X(int, XNextEvent, (Display *, XEvent *))                                                                      \
    X(int, XFlush, (Display *))                                                                                    \
    X(int, XSync, (Display *, int))                                                                                \
    X(int, XSendEvent, (Display *, Id, int, long, XEvent *))                                                       \
    X(int, XFilterEvent, (XEvent *, Id))                                                                           \
    X(int, XGetEventData, (Display *, Cookie *))                                                                   \
    X(void, XFreeEventData, (Display *, Cookie *))                                                                 \
    X(int, XQueryExtension, (Display *, const char *, int *, int *, int *))                                        \
    X(Id, XInternAtom, (Display *, const char *, int))                                                             \
    X(int, XFree, (void *))                                                                                        \
    X(Id, XCreateWindow, (Display *, Id, int, int, unsigned, unsigned, unsigned, int, unsigned, Visual *,          \
                          unsigned long, WindowAttributes *))                                                      \
    X(int, XDestroyWindow, (Display *, Id))                                                                        \
    X(int, XMapWindow, (Display *, Id))                                                                            \
    X(int, XMapRaised, (Display *, Id))                                                                            \
    X(int, XRaiseWindow, (Display *, Id))                                                                          \
    X(int, XMoveWindow, (Display *, Id, int, int))                                                                 \
    X(int, XMoveResizeWindow, (Display *, Id, int, int, unsigned, unsigned))                                       \
    X(int, XSelectInput, (Display *, Id, long))                                                                    \
    X(int, XTranslateCoordinates, (Display *, Id, Id, int, int, int *, int *, Id *))                               \
    X(int, XSetInputFocus, (Display *, Id, int, Time))                                                             \
    X(int, XSetTransientForHint, (Display *, Id, Id))                                                              \
    X(void, XSetWMNormalHints, (Display *, Id, SizeHints *))                                                       \
    X(int, XSetWMHints, (Display *, Id, WmHints *))                                                                \
    X(int, XSetWMProtocols, (Display *, Id, Id *, int))                                                            \
    X(int, XChangeProperty, (Display *, Id, Id, Id, int, int, const unsigned char *, int))                         \
    X(int, XDeleteProperty, (Display *, Id, Id))                                                                   \
    X(int, XGetWindowProperty, (Display *, Id, Id, long, long, int, Id, Id *, int *, unsigned long *,              \
                                unsigned long *, unsigned char **))                                                \
    X(int, XSetSelectionOwner, (Display *, Id, Id, Time))                                                          \
    X(Id, XGetSelectionOwner, (Display *, Id))                                                                     \
    X(int, XConvertSelection, (Display *, Id, Id, Id, Id, Time))                                                   \
    X(long, XMaxRequestSize, (Display *))                                                                          \
    X(long, XExtendedMaxRequestSize, (Display *))                                                                  \
    X(Id, XCreateFontCursor, (Display *, unsigned))                                                                \
    X(Id, XCreateBitmapFromData, (Display *, Id, const char *, unsigned, unsigned))                                \
    X(Id, XCreatePixmapCursor, (Display *, Id, Id, Color *, Color *, unsigned, unsigned))                          \
    X(int, XFreePixmap, (Display *, Id))                                                                           \
    X(int, XDefineCursor, (Display *, Id, Id))                                                                     \
    X(int, XFreeCursor, (Display *, Id))                                                                           \
    X(int, XLookupString, (InputEvent *, char *, int, KeySym *, void *))                                           \
    X(KeySym, XkbKeycodeToKeysym, (Display *, unsigned char, int, int))                                            \
    X(int, XkbSetDetectableAutoRepeat, (Display *, int, int *))                                                    \
    X(int, XRefreshKeyboardMapping, (XEvent *))                                                                    \
    X(char *, XSetLocaleModifiers, (const char *))                                                                 \
    X(InputMethod *, XOpenIM, (Display *, void *, char *, char *))                                                 \
    X(int, XCloseIM, (InputMethod *))                                                                              \
    X(char *, XGetIMValues, (InputMethod *, ...))                                                                  \
    X(char *, XSetIMValues, (InputMethod *, ...))                                                                  \
    X(InputContext *, XCreateIC, (InputMethod *, ...))                                                             \
    X(void, XDestroyIC, (InputContext *))                                                                          \
    X(char *, XSetICValues, (InputContext *, ...))                                                                 \
    X(char *, XGetICValues, (InputContext *, ...))                                                                 \
    X(void, XSetICFocus, (InputContext *))                                                                         \
    X(void, XUnsetICFocus, (InputContext *))                                                                       \
    X(char *, Xutf8ResetIC, (InputContext *))                                                                      \
    X(int, Xutf8LookupString, (InputContext *, InputEvent *, char *, int, KeySym *, int *))                        \
    X(void *, XVaCreateNestedList, (int, ...))

#define FINLET_XINPUT(X)                                                                                           \
    X(int, XIQueryVersion, (Display *, int *, int *))                                                              \
    X(int, XISelectEvents, (Display *, Id, DeviceMask *, int))                                                     \
    X(DeviceInfo *, XIQueryDevice, (Display *, int, int *))                                                        \
    X(void, XIFreeDeviceInfo, (DeviceInfo *))

#define FINLET_XCURSOR(X) X(Id, XcursorLibraryLoadCursor, (Display *, const char *))

#define FINLET_XRANDR(X)                                                                                           \
    X(MonitorInfo *, XRRGetMonitors, (Display *, Id, int, int *))                                                  \
    X(void, XRRFreeMonitors, (MonitorInfo *))

#define FINLET_XKBCOMMON(X) X(std::uint32_t, xkb_keysym_to_utf32, (std::uint32_t))

/* The selection that is the clipboard: the tests take another and leave the user's alone. */
inline const char *clipboard_name = "CLIPBOARD";

struct Xlib {
#define X(result, name, parameters) result(*name) parameters = nullptr;
    FINLET_XLIB(X)
    FINLET_XINPUT(X)
    FINLET_XCURSOR(X)
    FINLET_XRANDR(X)
    FINLET_XKBCOMMON(X)
#undef X
    bool input = false, cursor = false, randr = false, xkbcommon = false;    // what there is

    /* Whether X11 itself is there. (The libraries stay loaded: they do not take being unloaded.) */
    bool load() {
        auto open = [](const char *name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); };
        void *library = nullptr;
        bool all = true;
#define X(result, name, parameters)                                              \
    name = reinterpret_cast<result(*) parameters>(dlsym(library, #name));        \
    all = all && name;
        if (!(library = open("libX11.so.6"))) return false;
        FINLET_XLIB(X)
        if (!all) return false;
        if ((library = open("libXi.so.6"))) {
            FINLET_XINPUT(X)
            input = all;
        }
        all = true;
        if ((library = open("libXcursor.so.1"))) {
            FINLET_XCURSOR(X)
            cursor = all;
        }
        all = true;
        if ((library = open("libXrandr.so.2"))) {
            FINLET_XRANDR(X)
            randr = all;
        }
        all = true;
        if ((library = open("libxkbcommon.so.0"))) {
            FINLET_XKBCOMMON(X)
            xkbcommon = all;
        }
#undef X
        return true;
    }
};

}  // namespace finlet::x11

#endif
