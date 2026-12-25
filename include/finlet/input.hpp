/*
 * Input as a platform backend gives it to Finlet: one Event at a time, in the
 * order they happened. Keys are physical positions (a US layout's names: Key::a
 * is the key left of S wherever it is labelled); Event::codepoint carries the
 * layout's meaning of the key for shortcuts, and typed text comes as text
 * events, never from key events.
 */
#ifndef FINLET_INPUT_HPP
#define FINLET_INPUT_HPP

#include <cstdint>
#include <string>

#include "finlet/types.hpp"

namespace finlet {

enum class Key : std::uint16_t {
    unknown = 0,
    a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r, s, t, u, v, w, x, y, z,
    digit0, digit1, digit2, digit3, digit4, digit5, digit6, digit7, digit8, digit9,
    enter, escape, backspace, tab, space,
    minus, equals, left_bracket, right_bracket, backslash, semicolon, apostrophe, grave,
    comma, period, slash, caps_lock,
    f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12,
    f13, f14, f15, f16, f17, f18, f19, f20, f21, f22, f23, f24,
    print_screen, scroll_lock, pause, insert, home, page_up, delete_, end, page_down,
    right, left, down, up,
    num_lock, kp_divide, kp_multiply, kp_minus, kp_plus, kp_enter,
    kp_1, kp_2, kp_3, kp_4, kp_5, kp_6, kp_7, kp_8, kp_9, kp_0, kp_period,
    application, international1, international2, international3, international4, international5,
    lang1, lang2,   // Korean Hangul/Hanja; Japanese keyboards use international2..5 for kana and conversion
    left_ctrl, left_shift, left_alt, left_super, right_ctrl, right_shift, right_alt, right_super,
    count_
};

/* Modifier keys held during an event (bit flags). `primary` is Ctrl, or Command
   on macOS: the modifier of the platform's usual shortcuts (copy, paste, undo). */
enum Modifiers : std::uint16_t {
    mod_none = 0,
    mod_shift = 1 << 0,
    mod_ctrl = 1 << 1,
    mod_alt = 1 << 2,
    mod_super = 1 << 3,
    mod_primary = 1 << 4,
};

enum class PointerButton : std::uint8_t { none, left, right, middle, x1, x2 };

enum class PointerKind : std::uint8_t { mouse, touch, pen };

enum class EventType : std::uint8_t {
    pointer_enter,   // the mouse entered the window; pos
    pointer_leave,   // the mouse left the window, or a pen its range (the pointer id ends then); pointer, kind
    pointer_move,    // pos; pointer, kind, pressure
    pointer_down,    // pos, button; pointer, kind, pressure
    pointer_up,      // pos, button; pointer, kind
    pointer_cancel,  // the platform took the pointer (a system gesture): drop its press without a click; pointer
    wheel,           // pos, delta (lines; positive y scrolls up, positive x right), precise
    key_down,        // key, codepoint, mods, repeat
    key_up,          // key, codepoint, mods
    text,            // text: committed text (typed, or from an input method)
    composition,     // text: an input method's uncommitted text ("" ends it); cursor, selection_length
    clipboard_text,  // text: the answer to Platform::request_clipboard_text
    window_focus,    // the window got keyboard focus
    window_blur,     // the window lost it
    window_resize,   // size: the new size in logical pixels
    window_scale,    // scale: the display scale changed (moved to another screen, settings)
    window_move,     // pos: the window's new position on the screen, where the platform knows it
    window_minimize, // hidden: minimised or fully covered; nothing needs drawing
    window_restore,  // shown again
    window_close,    // the user asked to close the window
    files_over,      // files are dragged over the window, from outside: pos
    files_leave,     // ... and no longer
    files_drop,      // they were let go of: pos; text: their paths, each on a line. No files_leave follows
    clipboard_image, // text: the answer to Platform::request_clipboard_image, a picture file's bytes; none: ""
};

struct Event {
    EventType type = EventType::pointer_move;
    WindowId window = 0;
    double time = 0.0;              // seconds, on any clock that does not go back
    basic::Vec2 pos;                       // pointer events, wheel: logical pixels in the window; window_move: on the screen
    basic::Vec2 delta;                     // wheel
    basic::Vec2 size;                      // window_resize
    float scale = 1.0f;             // window_scale: framebuffer pixels per logical pixel
    float pressure = 1.0f;          // pointer events: 0..1 (1 for a mouse button held, 0 for none)
    std::uint64_t pointer = 0;      // 0 for the mouse; a finger's or pen's id otherwise
    PointerKind kind = PointerKind::mouse;   // also when the platform reports a finger as the mouse
    PointerButton button = PointerButton::none;
    bool precise = false;           // wheel: a touchpad's or high-resolution wheel's fractional delta
    bool repeat = false;            // key_down: held down and repeating
    Key key = Key::unknown;
    char32_t codepoint = 0;         // key events: the character the layout gives the key without modifiers, 0 if none
    std::uint16_t mods = mod_none;  // Modifiers held: key and pointer events, wheel
    std::string text;               // text, composition, clipboard_text, files_drop: UTF-8
    std::int32_t cursor = 0;        // composition: cursor position in code points
    std::int32_t selection_length = 0;  // composition: selected (being converted) code points from the cursor
};

}  // namespace finlet

#endif
