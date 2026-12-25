#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "finlet/sdl3.hpp"

namespace finlet::sdl3 {

namespace {

struct KeyPair {
    SDL_Scancode sdl;
    Key key;
};

constexpr KeyPair key_table[] = {
    {SDL_SCANCODE_A, Key::a}, {SDL_SCANCODE_B, Key::b}, {SDL_SCANCODE_C, Key::c},
    {SDL_SCANCODE_D, Key::d}, {SDL_SCANCODE_E, Key::e}, {SDL_SCANCODE_F, Key::f},
    {SDL_SCANCODE_G, Key::g}, {SDL_SCANCODE_H, Key::h}, {SDL_SCANCODE_I, Key::i},
    {SDL_SCANCODE_J, Key::j}, {SDL_SCANCODE_K, Key::k}, {SDL_SCANCODE_L, Key::l},
    {SDL_SCANCODE_M, Key::m}, {SDL_SCANCODE_N, Key::n}, {SDL_SCANCODE_O, Key::o},
    {SDL_SCANCODE_P, Key::p}, {SDL_SCANCODE_Q, Key::q}, {SDL_SCANCODE_R, Key::r},
    {SDL_SCANCODE_S, Key::s}, {SDL_SCANCODE_T, Key::t}, {SDL_SCANCODE_U, Key::u},
    {SDL_SCANCODE_V, Key::v}, {SDL_SCANCODE_W, Key::w}, {SDL_SCANCODE_X, Key::x},
    {SDL_SCANCODE_Y, Key::y}, {SDL_SCANCODE_Z, Key::z},
    {SDL_SCANCODE_0, Key::digit0}, {SDL_SCANCODE_1, Key::digit1}, {SDL_SCANCODE_2, Key::digit2},
    {SDL_SCANCODE_3, Key::digit3}, {SDL_SCANCODE_4, Key::digit4}, {SDL_SCANCODE_5, Key::digit5},
    {SDL_SCANCODE_6, Key::digit6}, {SDL_SCANCODE_7, Key::digit7}, {SDL_SCANCODE_8, Key::digit8},
    {SDL_SCANCODE_9, Key::digit9},
    {SDL_SCANCODE_RETURN, Key::enter}, {SDL_SCANCODE_ESCAPE, Key::escape},
    {SDL_SCANCODE_BACKSPACE, Key::backspace}, {SDL_SCANCODE_TAB, Key::tab},
    {SDL_SCANCODE_SPACE, Key::space}, {SDL_SCANCODE_MINUS, Key::minus},
    {SDL_SCANCODE_EQUALS, Key::equals}, {SDL_SCANCODE_LEFTBRACKET, Key::left_bracket},
    {SDL_SCANCODE_RIGHTBRACKET, Key::right_bracket}, {SDL_SCANCODE_BACKSLASH, Key::backslash},
    {SDL_SCANCODE_NONUSHASH, Key::backslash}, {SDL_SCANCODE_SEMICOLON, Key::semicolon},
    {SDL_SCANCODE_APOSTROPHE, Key::apostrophe}, {SDL_SCANCODE_GRAVE, Key::grave},
    {SDL_SCANCODE_COMMA, Key::comma}, {SDL_SCANCODE_PERIOD, Key::period},
    {SDL_SCANCODE_SLASH, Key::slash}, {SDL_SCANCODE_CAPSLOCK, Key::caps_lock},
    {SDL_SCANCODE_F1, Key::f1}, {SDL_SCANCODE_F2, Key::f2}, {SDL_SCANCODE_F3, Key::f3},
    {SDL_SCANCODE_F4, Key::f4}, {SDL_SCANCODE_F5, Key::f5}, {SDL_SCANCODE_F6, Key::f6},
    {SDL_SCANCODE_F7, Key::f7}, {SDL_SCANCODE_F8, Key::f8}, {SDL_SCANCODE_F9, Key::f9},
    {SDL_SCANCODE_F10, Key::f10}, {SDL_SCANCODE_F11, Key::f11}, {SDL_SCANCODE_F12, Key::f12},
    {SDL_SCANCODE_F13, Key::f13}, {SDL_SCANCODE_F14, Key::f14}, {SDL_SCANCODE_F15, Key::f15},
    {SDL_SCANCODE_F16, Key::f16}, {SDL_SCANCODE_F17, Key::f17}, {SDL_SCANCODE_F18, Key::f18},
    {SDL_SCANCODE_F19, Key::f19}, {SDL_SCANCODE_F20, Key::f20}, {SDL_SCANCODE_F21, Key::f21},
    {SDL_SCANCODE_F22, Key::f22}, {SDL_SCANCODE_F23, Key::f23}, {SDL_SCANCODE_F24, Key::f24},
    {SDL_SCANCODE_PRINTSCREEN, Key::print_screen}, {SDL_SCANCODE_SCROLLLOCK, Key::scroll_lock},
    {SDL_SCANCODE_PAUSE, Key::pause}, {SDL_SCANCODE_INSERT, Key::insert},
    {SDL_SCANCODE_HOME, Key::home}, {SDL_SCANCODE_PAGEUP, Key::page_up},
    {SDL_SCANCODE_DELETE, Key::delete_}, {SDL_SCANCODE_END, Key::end},
    {SDL_SCANCODE_PAGEDOWN, Key::page_down}, {SDL_SCANCODE_RIGHT, Key::right},
    {SDL_SCANCODE_LEFT, Key::left}, {SDL_SCANCODE_DOWN, Key::down}, {SDL_SCANCODE_UP, Key::up},
    {SDL_SCANCODE_NUMLOCKCLEAR, Key::num_lock}, {SDL_SCANCODE_KP_DIVIDE, Key::kp_divide},
    {SDL_SCANCODE_KP_MULTIPLY, Key::kp_multiply}, {SDL_SCANCODE_KP_MINUS, Key::kp_minus},
    {SDL_SCANCODE_KP_PLUS, Key::kp_plus}, {SDL_SCANCODE_KP_ENTER, Key::kp_enter},
    {SDL_SCANCODE_KP_1, Key::kp_1}, {SDL_SCANCODE_KP_2, Key::kp_2}, {SDL_SCANCODE_KP_3, Key::kp_3},
    {SDL_SCANCODE_KP_4, Key::kp_4}, {SDL_SCANCODE_KP_5, Key::kp_5}, {SDL_SCANCODE_KP_6, Key::kp_6},
    {SDL_SCANCODE_KP_7, Key::kp_7}, {SDL_SCANCODE_KP_8, Key::kp_8}, {SDL_SCANCODE_KP_9, Key::kp_9},
    {SDL_SCANCODE_KP_0, Key::kp_0}, {SDL_SCANCODE_KP_PERIOD, Key::kp_period},
    {SDL_SCANCODE_APPLICATION, Key::application},
    {SDL_SCANCODE_INTERNATIONAL1, Key::international1}, {SDL_SCANCODE_INTERNATIONAL2, Key::international2},
    {SDL_SCANCODE_INTERNATIONAL3, Key::international3}, {SDL_SCANCODE_INTERNATIONAL4, Key::international4},
    {SDL_SCANCODE_INTERNATIONAL5, Key::international5},
    {SDL_SCANCODE_LANG1, Key::lang1}, {SDL_SCANCODE_LANG2, Key::lang2},
    {SDL_SCANCODE_LCTRL, Key::left_ctrl}, {SDL_SCANCODE_LSHIFT, Key::left_shift},
    {SDL_SCANCODE_LALT, Key::left_alt}, {SDL_SCANCODE_LGUI, Key::left_super},
    {SDL_SCANCODE_RCTRL, Key::right_ctrl}, {SDL_SCANCODE_RSHIFT, Key::right_shift},
    {SDL_SCANCODE_RALT, Key::right_alt}, {SDL_SCANCODE_RGUI, Key::right_super},
};

std::uint16_t mods_from(SDL_Keymod m) noexcept {
    std::uint16_t out = mod_none;
    if (m & SDL_KMOD_SHIFT) out |= mod_shift;
    if (m & SDL_KMOD_CTRL) out |= mod_ctrl;
    if (m & SDL_KMOD_ALT) out |= mod_alt;
    if (m & SDL_KMOD_GUI) out |= mod_super;
#if defined(SDL_PLATFORM_APPLE)
    if (m & SDL_KMOD_GUI) out |= mod_primary;
#else
    if (m & SDL_KMOD_CTRL) out |= mod_primary;
#endif
    return out;
}

PointerButton button_from(Uint8 b) noexcept {
    switch (b) {
    case SDL_BUTTON_LEFT: return PointerButton::left;
    case SDL_BUTTON_RIGHT: return PointerButton::right;
    case SDL_BUTTON_MIDDLE: return PointerButton::middle;
    case SDL_BUTTON_X1: return PointerButton::x1;
    case SDL_BUTTON_X2: return PointerButton::x2;
    default: return PointerButton::none;
    }
}

double seconds(Uint64 ns) noexcept { return static_cast<double>(ns) / 1.0e9; }

SDL_SystemCursor system_cursor(Cursor c) noexcept {
    switch (c) {
    case Cursor::text: return SDL_SYSTEM_CURSOR_TEXT;
    case Cursor::pointer: return SDL_SYSTEM_CURSOR_POINTER;
    case Cursor::crosshair: return SDL_SYSTEM_CURSOR_CROSSHAIR;
    case Cursor::move: return SDL_SYSTEM_CURSOR_MOVE;
    case Cursor::not_allowed: return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
    case Cursor::wait: return SDL_SYSTEM_CURSOR_WAIT;
    case Cursor::progress: return SDL_SYSTEM_CURSOR_PROGRESS;
    case Cursor::resize_ew: return SDL_SYSTEM_CURSOR_EW_RESIZE;
    case Cursor::resize_ns: return SDL_SYSTEM_CURSOR_NS_RESIZE;
    case Cursor::resize_nwse: return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
    case Cursor::resize_nesw: return SDL_SYSTEM_CURSOR_NESW_RESIZE;
    default: return SDL_SYSTEM_CURSOR_DEFAULT;
    }
}

SDL_TextInputType text_input_type(TextInputKind k) noexcept {
    switch (k) {
    case TextInputKind::number: return SDL_TEXTINPUT_TYPE_NUMBER;
    case TextInputKind::email: return SDL_TEXTINPUT_TYPE_TEXT_EMAIL;
    case TextInputKind::password: return SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN;
    default: return SDL_TEXTINPUT_TYPE_TEXT;   // SDL has no type of its own for URLs
    }
}

int round_int(float v) noexcept { return static_cast<int>(std::lround(v)); }

/* A position in SDL's window coordinates as logical pixels, and back. */
basic::Vec2 to_logical(float x, float y, float unit) noexcept { return {x / unit, y / unit}; }
int to_sdl(float v, float unit) noexcept { return round_int(v * unit); }

}  // namespace

Key key_from_scancode(SDL_Scancode scancode) noexcept {
    for (const KeyPair &p : key_table)
        if (p.sdl == scancode) return p.key;
    return Key::unknown;
}

Platform::Platform(SDL_Window *main, PlatformOptions options) : options_(options) {
    Win w;
    w.sdl = main;
    if (main) update_scale(w);
    windows_[0] = w;
    if (main) by_sdl_[SDL_GetWindowID(main)] = 0;
    wake_event_ = SDL_RegisterEvents(1);
}

Platform::~Platform() {
    // Windows made here, children first (destroy_window closes a window's children).
    while (true) {
        WindowId victim = 0;
        for (const auto &[id, w] : windows_)
            if (id != 0) {
                victim = id;
                break;
            }
        if (victim == 0) break;
        destroy_window(victim);
    }
    for (SDL_Cursor *&c : cursors_)
        if (c) SDL_DestroyCursor(c);
}

Platform::Win *Platform::find(WindowId id) noexcept {
    auto it = windows_.find(id);
    return it == windows_.end() || !it->second.sdl ? nullptr : &it->second;
}
const Platform::Win *Platform::find(WindowId id) const noexcept {
    auto it = windows_.find(id);
    return it == windows_.end() || !it->second.sdl ? nullptr : &it->second;
}

bool Platform::update_scale(Win &w) const noexcept {
    float density = SDL_GetWindowPixelDensity(w.sdl);   // framebuffer pixels per window coordinate
    if (!(density > 0.0f)) density = 1.0f;
    float scale = options_.scale > 0.0f ? options_.scale : SDL_GetWindowDisplayScale(w.sdl);
    if (!(scale > 0.0f)) scale = density;
    float unit = scale / density;
    if (scale == w.scale && unit == w.unit) return false;
    w.scale = scale;
    w.unit = unit;
    return true;
}

float Platform::unit(WindowId id) const noexcept {
    const Win *w = find(id);
    return w ? w->unit : 1.0f;
}

SDL_Window *Platform::window(WindowId id) const noexcept {
    const Win *w = find(id);
    return w ? w->sdl : nullptr;
}

bool Platform::window_id(SDL_WindowID sdl, WindowId &out) const noexcept {
    auto it = by_sdl_.find(sdl);
    if (it == by_sdl_.end()) return false;
    out = it->second;
    return true;
}

basic::Vec2 Platform::window_size(WindowId id) const noexcept {
    const Win *w = find(id);
    int width = 0, height = 0;
    if (w) SDL_GetWindowSize(w->sdl, &width, &height);
    return to_logical(static_cast<float>(width), static_cast<float>(height), unit(id));
}

float Platform::window_scale(WindowId id) const noexcept {
    const Win *w = find(id);
    return w ? w->scale : 1.0f;
}

std::uint64_t Platform::pointer_id(PointerKind kind, std::uint64_t raw) {
    auto &map = pointers_[static_cast<int>(kind)];
    auto it = map.find(raw);
    if (it != map.end()) return it->second;
    std::uint64_t id = next_pointer_++;
    map.emplace(raw, id);
    return id;
}

void Platform::release_pointer(PointerKind kind, std::uint64_t raw) {
    pointers_[static_cast<int>(kind)].erase(raw);
}

void Platform::translate(const SDL_Event &e, Vector<Event> &out) {
    if (e.type == wake_event_) return;

    // The window an event belongs to; false for windows not ours.
    auto ours = [this](SDL_WindowID sdl, WindowId &id) { return window_id(sdl, id); };
    Event ev;
    ev.time = seconds(e.common.timestamp);

    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
        if (e.motion.which == SDL_TOUCH_MOUSEID || e.motion.which == SDL_PEN_MOUSEID) return;
        if (!ours(e.motion.windowID, ev.window)) return;
        ev.type = EventType::pointer_move;
        ev.pos = to_logical(e.motion.x, e.motion.y, unit(ev.window));
        ev.mods = mods_from(SDL_GetModState());
        ev.pressure = e.motion.state ? 1.0f : 0.0f;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.which == SDL_TOUCH_MOUSEID || e.button.which == SDL_PEN_MOUSEID) return;
        if (!ours(e.button.windowID, ev.window)) return;
        ev.type = e.button.down ? EventType::pointer_down : EventType::pointer_up;
        ev.pos = to_logical(e.button.x, e.button.y, unit(ev.window));
        ev.mods = mods_from(SDL_GetModState());
        ev.button = button_from(e.button.button);
        ev.pressure = e.button.down ? 1.0f : 0.0f;
        if (ev.button == PointerButton::none) return;
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        if (!ours(e.wheel.windowID, ev.window)) return;
        float flip = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
        ev.type = EventType::wheel;
        ev.pos = to_logical(e.wheel.mouse_x, e.wheel.mouse_y, unit(ev.window));
        ev.mods = mods_from(SDL_GetModState());
        ev.delta = {e.wheel.x * flip, e.wheel.y * flip};
        ev.precise = e.wheel.x != std::floor(e.wheel.x) || e.wheel.y != std::floor(e.wheel.y);
        break;
    }
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED: {
        if (e.tfinger.touchID == SDL_MOUSE_TOUCHID) return;   // made up from the mouse
        if (!ours(e.tfinger.windowID, ev.window)) return;
        basic::Vec2 size = window_size(ev.window);
        ev.kind = PointerKind::touch;
        ev.pos = {e.tfinger.x * size.x, e.tfinger.y * size.y};
        ev.mods = mods_from(SDL_GetModState());
        ev.pressure = e.tfinger.pressure;
        ev.pointer = pointer_id(PointerKind::touch, e.tfinger.fingerID);
        if (e.type == SDL_EVENT_FINGER_DOWN) {
            ev.type = EventType::pointer_down;
            ev.button = PointerButton::left;
        } else if (e.type == SDL_EVENT_FINGER_UP) {
            ev.type = EventType::pointer_up;
            ev.button = PointerButton::left;
            ev.pressure = 0.0f;
            release_pointer(PointerKind::touch, e.tfinger.fingerID);
        } else if (e.type == SDL_EVENT_FINGER_CANCELED) {
            ev.type = EventType::pointer_cancel;
            release_pointer(PointerKind::touch, e.tfinger.fingerID);
        } else {
            ev.type = EventType::pointer_move;
        }
        break;
    }
    case SDL_EVENT_PEN_AXIS:
        if (e.paxis.axis == SDL_PEN_AXIS_PRESSURE) pen_pressure_[e.paxis.which] = e.paxis.value;
        return;
    case SDL_EVENT_PEN_PROXIMITY_OUT: {
        // The pen went away: its pointer ends, so nothing stays hovered under it.
        auto &pens = pointers_[static_cast<int>(PointerKind::pen)];
        auto it = pens.find(e.pproximity.which);
        const bool known = it != pens.end();
        if (known) ev.pointer = it->second;
        pen_pressure_.erase(e.pproximity.which);
        release_pointer(PointerKind::pen, e.pproximity.which);
        if (!known || !ours(e.pproximity.windowID, ev.window)) return;
        ev.type = EventType::pointer_leave;
        ev.kind = PointerKind::pen;
        ev.pressure = 0.0f;
        break;
    }
    case SDL_EVENT_PEN_MOTION:
        if (!ours(e.pmotion.windowID, ev.window)) return;
        ev.type = EventType::pointer_move;
        ev.kind = PointerKind::pen;
        ev.pos = to_logical(e.pmotion.x, e.pmotion.y, unit(ev.window));
        ev.mods = mods_from(SDL_GetModState());
        ev.pointer = pointer_id(PointerKind::pen, e.pmotion.which);
        ev.pressure = (e.pmotion.pen_state & SDL_PEN_INPUT_DOWN) ? pen_pressure_[e.pmotion.which] : 0.0f;
        break;
    case SDL_EVENT_PEN_DOWN:
    case SDL_EVENT_PEN_UP:
        if (!ours(e.ptouch.windowID, ev.window)) return;
        ev.type = e.ptouch.down ? EventType::pointer_down : EventType::pointer_up;
        ev.kind = PointerKind::pen;
        ev.pos = to_logical(e.ptouch.x, e.ptouch.y, unit(ev.window));
        ev.mods = mods_from(SDL_GetModState());
        ev.button = PointerButton::left;
        ev.pointer = pointer_id(PointerKind::pen, e.ptouch.which);
        ev.pressure = e.ptouch.down ? pen_pressure_[e.ptouch.which] : 0.0f;
        break;
    case SDL_EVENT_PEN_BUTTON_DOWN:
    case SDL_EVENT_PEN_BUTTON_UP:
        // A pen's barrel buttons: the first as the right button, the second as the middle.
        if (!ours(e.pbutton.windowID, ev.window)) return;
        if (e.pbutton.button == 1) ev.button = PointerButton::right;
        else if (e.pbutton.button == 2) ev.button = PointerButton::middle;
        else return;
        ev.type = e.pbutton.down ? EventType::pointer_down : EventType::pointer_up;
        ev.kind = PointerKind::pen;
        ev.pos = to_logical(e.pbutton.x, e.pbutton.y, unit(ev.window));
        ev.mods = mods_from(SDL_GetModState());
        ev.pointer = pointer_id(PointerKind::pen, e.pbutton.which);
        ev.pressure = e.pbutton.down ? 1.0f : 0.0f;
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        if (!ours(e.key.windowID, ev.window)) return;
        ev.type = e.key.down ? EventType::key_down : EventType::key_up;
        ev.key = key_from_scancode(e.key.scancode);
        ev.mods = mods_from(e.key.mod);
        ev.repeat = e.key.repeat;
        SDL_Keycode k = SDL_GetKeyFromScancode(e.key.scancode, SDL_KMOD_NONE, false);
        if (!(k & SDLK_SCANCODE_MASK) && k >= 0x20 && k != 0x7f) ev.codepoint = static_cast<char32_t>(k);
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        if (!ours(e.text.windowID, ev.window)) return;
        ev.type = EventType::text;
        ev.text = e.text.text ? e.text.text : "";
        break;
    case SDL_EVENT_TEXT_EDITING:
        if (!ours(e.edit.windowID, ev.window)) return;
        ev.type = EventType::composition;
        ev.text = e.edit.text ? e.edit.text : "";
        ev.cursor = e.edit.start < 0 ? 0 : e.edit.start;
        ev.selection_length = e.edit.length < 0 ? 0 : e.edit.length;
        break;
    case SDL_EVENT_DROP_BEGIN:
        files_.clear();
        return;
    case SDL_EVENT_DROP_FILE:
        if (e.drop.data) files_ += (files_.empty() ? "" : "\n") + std::string(e.drop.data);
        return;
    case SDL_EVENT_DROP_POSITION:
    case SDL_EVENT_DROP_COMPLETE:    // (also when they left)
        if (!ours(e.drop.windowID, ev.window)) return;
        ev.type = e.type == SDL_EVENT_DROP_POSITION ? EventType::files_over
                  : files_.empty()                  ? EventType::files_leave
                                                    : EventType::files_drop;
        ev.pos = to_logical(e.drop.x, e.drop.y, unit(ev.window));
        ev.mods = mods_from(SDL_GetModState());
        if (ev.type == EventType::files_drop) ev.text = std::exchange(files_, {});
        break;
    case SDL_EVENT_WINDOW_MOUSE_ENTER: {
        if (!ours(e.window.windowID, ev.window)) return;
        float x = 0.0f, y = 0.0f;
        SDL_GetMouseState(&x, &y);
        if (Win *w = find(ev.window)) show_cursor(w->cursor);
        ev.type = EventType::pointer_enter;
        ev.pos = to_logical(x, y, unit(ev.window));
        break;
    }
    case SDL_EVENT_RENDER_DEVICE_RESET:    // its textures are gone
        if (ours(e.render.windowID, ev.window) && renderer_) renderer_->forget_uploads(ev.window);
        return;
    case SDL_EVENT_RENDER_DEVICE_LOST:     // and so is it: another is made
        if (ours(e.render.windowID, ev.window) && renderer_) renderer_->forget_window(ev.window);
        return;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (!ours(e.window.windowID, ev.window)) return;
        ev.type = EventType::pointer_leave;
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (!ours(e.window.windowID, ev.window)) return;
        ev.type = e.type == SDL_EVENT_WINDOW_FOCUS_GAINED ? EventType::window_focus : EventType::window_blur;
        break;
    case SDL_EVENT_WINDOW_RESIZED:
        if (!ours(e.window.windowID, ev.window)) return;
        ev.type = EventType::window_resize;
        ev.size = to_logical(static_cast<float>(e.window.data1), static_cast<float>(e.window.data2), unit(ev.window));
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: {
        if (!ours(e.window.windowID, ev.window)) return;
        Win *w = find(ev.window);
        const float old_unit = w->unit;
        if (!update_scale(*w)) return;
        ev.type = EventType::window_scale;
        ev.scale = w->scale;
        if (w->unit != old_unit) {
            // The same SDL size is another size in logical pixels, and SDL reports no resize.
            Event resize = ev;
            resize.type = EventType::window_resize;
            resize.size = window_size(ev.window);
            out.push_back(std::move(ev));
            out.push_back(std::move(resize));
            return;
        }
        break;
    }
    case SDL_EVENT_WINDOW_MOVED:
        if (!ours(e.window.windowID, ev.window)) return;
        ev.type = EventType::window_move;
        ev.pos = to_logical(static_cast<float>(e.window.data1), static_cast<float>(e.window.data2), unit(ev.window));
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_OCCLUDED:
    case SDL_EVENT_WINDOW_HIDDEN:
        if (!ours(e.window.windowID, ev.window)) return;
        ev.type = EventType::window_minimize;
        break;
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_EXPOSED:
        if (!ours(e.window.windowID, ev.window)) return;
        ev.type = EventType::window_restore;
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (!ours(e.window.windowID, ev.window)) return;
        ev.type = EventType::window_close;
        break;
    default:
        return;
    }
    out.push_back(std::move(ev));
}

void Platform::take_pending(Vector<Event> &out) {
    for (Event &e : pending_) out.push_back(std::move(e));
    pending_.clear();
}

PlatformCapabilities Platform::capabilities() const {
    PlatformCapabilities c;
    const char *driver = SDL_GetCurrentVideoDriver();
    auto is = [driver](const char *name) { return driver && std::strcmp(driver, name) == 0; };
    // The offscreen and dummy drivers make windows but no popups.
    c.windows = true;
    c.popup_windows = !is("offscreen") && !is("dummy");
    c.position_windows = !is("wayland");
    return c;
}

void Platform::request_clipboard_text(WindowId window) {
    Event e;
    e.type = EventType::clipboard_text;
    e.window = window;
    e.time = seconds(SDL_GetTicksNS());
    if (char *text = SDL_GetClipboardText()) {
        e.text = text;
        SDL_free(text);
    }
    pending_.push_back(std::move(e));
}

void Platform::set_clipboard_text(std::string_view text) {
    std::string copy(text);   // SDL wants it NUL-terminated
    SDL_SetClipboardText(copy.c_str());
}

bool Platform::request_clipboard_image(WindowId window) {
    Event e;
    e.type = EventType::clipboard_image;
    e.window = window;
    e.time = seconds(SDL_GetTicksNS());
    for (const char *type : {"image/png", "image/bmp"}) {
        std::size_t size = 0;
        void *data = SDL_GetClipboardData(type, &size);
        if (data) e.text.assign(static_cast<const char *>(data), size);
        SDL_free(data);
        if (!e.text.empty()) break;
    }
    pending_.push_back(std::move(e));
    return true;
}

bool Platform::set_clipboard_image(const ClipboardImage &image) {
    struct Files {
        std::string png, bmp;
    };
    auto *files = new Files{std::string(image.png), std::string(image.bmp)};
    const char *types[] = {"image/png", "image/bmp"};
    // (SDL frees them by the second function, also when it fails.)
    return SDL_SetClipboardData(
        [](void *user, const char *type, std::size_t *size) -> const void * {
            const auto *f = static_cast<const Files *>(user);
            const std::string *file = !type                                ? nullptr
                                      : std::strcmp(type, "image/png") == 0 ? &f->png
                                      : std::strcmp(type, "image/bmp") == 0 ? &f->bmp
                                                                            : nullptr;
            *size = file ? file->size() : 0;
            return file ? file->data() : nullptr;
        },
        [](void *user) { delete static_cast<Files *>(user); }, files, types, 2);
}

void Platform::set_cursor(WindowId window, Cursor cursor) {
    Win *w = find(window);
    if (!w) return;
    w->cursor = cursor;
    // SDL has one cursor for all windows: that of the one under the mouse.
    SDL_Window *under = SDL_GetMouseFocus();
    if (!under || under == w->sdl) show_cursor(cursor);
}

void Platform::show_cursor(Cursor cursor) {
    if (cursor == Cursor::hidden) {
        if (!cursor_hidden_) SDL_HideCursor();
        cursor_hidden_ = true;
        return;
    }
    if (cursor_hidden_) SDL_ShowCursor();
    cursor_hidden_ = false;
    auto i = static_cast<std::size_t>(cursor);
    if (i >= std::size(cursors_)) return;
    if (!cursors_[i]) cursors_[i] = SDL_CreateSystemCursor(system_cursor(cursor));
    if (cursors_[i]) SDL_SetCursor(cursors_[i]);
}

void Platform::start_text_input(WindowId window, TextInputKind kind, basic::Rect caret) {
    Win *w = find(window);
    if (!w) return;
    if (!w->text_input || w->text_kind != kind) {
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, text_input_type(kind));
        SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, kind == TextInputKind::multiline);
        SDL_StartTextInputWithProperties(w->sdl, props);
        SDL_DestroyProperties(props);
        w->text_input = true;
        w->text_kind = kind;
    }
    SDL_Rect r{to_sdl(caret.x, w->unit), to_sdl(caret.y, w->unit), to_sdl(caret.w, w->unit), to_sdl(caret.h, w->unit)};
    SDL_SetTextInputArea(w->sdl, &r, 0);
}

void Platform::stop_text_input(WindowId window) {
    Win *w = find(window);
    if (!w || !w->text_input) return;
    SDL_StopTextInput(w->sdl);
    w->text_input = false;
}

basic::Rect Platform::work_area(WindowId window) {
    Win *w = find(window);
    if (!w) return {};
    basic::Vec2 size = window_size(window);
    basic::Rect own{0.0f, 0.0f, size.x, size.y};
    SDL_Rect bounds;
    int x = 0, y = 0;
    SDL_DisplayID display = SDL_GetDisplayForWindow(w->sdl);
    if (!display || !SDL_GetDisplayUsableBounds(display, &bounds) || !SDL_GetWindowPosition(w->sdl, &x, &y))
        return own;
    basic::Vec2 origin = to_logical(static_cast<float>(bounds.x - x), static_cast<float>(bounds.y - y), w->unit);
    basic::Vec2 extent = to_logical(static_cast<float>(bounds.w), static_cast<float>(bounds.h), w->unit);
    return {origin.x, origin.y, extent.x, extent.y};
}

bool Platform::map_point(WindowId from, WindowId to, basic::Vec2 &at) {
    const Win *a = find(from), *b = find(to);
    int ax = 0, ay = 0, bx = 0, by = 0;
    if (!a || !b || (a != b && (!capabilities().position_windows || !SDL_GetWindowPosition(a->sdl, &ax, &ay) ||
                                !SDL_GetWindowPosition(b->sdl, &bx, &by))))
        return false;
    at = to_logical(static_cast<float>(ax - bx + to_sdl(at.x, a->unit)),
                    static_cast<float>(ay - by + to_sdl(at.y, a->unit)), b->unit);
    return true;
}

WindowId Platform::create_window(const WindowDesc &desc) {
    Win *parent = find(desc.parent);
    // The parent's (or the main window's) unit; a window that opens on a display of
    // another scale is resized below.
    const float parent_unit = unit(desc.parent);
    auto sized = [](float extent, float u) { return std::max(1, to_sdl(extent, u)); };
    int width = sized(desc.rect.w, parent_unit), height = sized(desc.rect.h, parent_unit);
    Win w;
    w.parent = desc.parent;
    w.popup = desc.popup;
    if (desc.popup) {
        if (!parent) return 0;
        w.sdl = SDL_CreatePopupWindow(parent->sdl, to_sdl(desc.rect.x, parent_unit),
                                      to_sdl(desc.rect.y, parent_unit), width, height,
                                      SDL_WINDOW_POPUP_MENU | SDL_WINDOW_NOT_FOCUSABLE |
                                          SDL_WINDOW_HIGH_PIXEL_DENSITY);
    } else {
        SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
        if (desc.resizable) flags |= SDL_WINDOW_RESIZABLE;
        if (!desc.decorated) flags |= SDL_WINDOW_BORDERLESS;
        if (desc.tool) flags |= SDL_WINDOW_UTILITY;
        std::string title = desc.title;
        w.sdl = SDL_CreateWindow(title.c_str(), width, height, flags);
        if (w.sdl) {
            if (parent && (desc.tool || desc.parent != 0)) {
                SDL_SetWindowParent(w.sdl, parent->sdl);
            }
            if (parent) {
                // With a parent (the main one included): relative to its top-left corner.
                int px = 0, py = 0;
                SDL_GetWindowPosition(parent->sdl, &px, &py);
                if (desc.parent != 0 || capabilities().position_windows)
                    SDL_SetWindowPosition(w.sdl, px + to_sdl(desc.rect.x, parent_unit), py + to_sdl(desc.rect.y, parent_unit));
            }
            SDL_ShowWindow(w.sdl);
        }
    }
    if (!w.sdl) return 0;
    update_scale(w);
    if (w.unit != parent_unit) SDL_SetWindowSize(w.sdl, sized(desc.rect.w, w.unit), sized(desc.rect.h, w.unit));
    WindowId id = next_window_++;
    windows_[id] = w;
    by_sdl_[SDL_GetWindowID(w.sdl)] = id;
    return id;
}

void Platform::destroy_window(WindowId window) {
    if (window == 0) return;   // the program's
    auto it = windows_.find(window);
    if (it == windows_.end()) return;
    // Children first: SDL closes them with their parent, and they must leave the tables.
    Vector<WindowId> children;
    for (const auto &[id, w] : windows_)
        if (id != 0 && w.parent == window) children.push_back(id);
    for (WindowId c : children) destroy_window(c);
    it = windows_.find(window);
    if (renderer_) renderer_->forget_window(window);
    by_sdl_.erase(SDL_GetWindowID(it->second.sdl));
    SDL_DestroyWindow(it->second.sdl);
    windows_.erase(it);
}

void Platform::set_window_rect(WindowId window, basic::Rect rect) {
    Win *w = find(window);
    if (!w) return;
    // A position is relative to the parent when there is one, so in its unit.
    const float at = window != 0 ? unit(w->parent) : w->unit;
    int x = to_sdl(rect.x, at), y = to_sdl(rect.y, at);
    if (w->popup) {
        SDL_SetWindowPosition(w->sdl, x, y);
    } else if (window != 0 && (w->parent != 0 || capabilities().position_windows)) {
        int px = 0, py = 0;
        if (const Win *parent = find(w->parent)) SDL_GetWindowPosition(parent->sdl, &px, &py);
        SDL_SetWindowPosition(w->sdl, px + x, py + y);
    } else if (window == 0 && capabilities().position_windows) {
        SDL_SetWindowPosition(w->sdl, x, y);
    }
    SDL_SetWindowSize(w->sdl, to_sdl(rect.w, w->unit), to_sdl(rect.h, w->unit));
}

void Platform::set_window_title(WindowId window, std::string_view title) {
    if (Win *w = find(window)) {
        std::string copy(title);
        SDL_SetWindowTitle(w->sdl, copy.c_str());
    }
}

void Platform::focus_window(WindowId window) {
    if (Win *w = find(window)) SDL_RaiseWindow(w->sdl);
}

bool Platform::open_url(std::string_view url) {
    if (!is_link(url)) return false;
    std::string copy(url);
    return SDL_OpenURL(copy.c_str());
}

void Platform::wake() {
    SDL_Event e;
    SDL_zero(e);
    e.type = wake_event_;
    SDL_PushEvent(&e);
}

}  // namespace finlet::sdl3
