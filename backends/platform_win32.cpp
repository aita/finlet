// The windowing library on Win32: windows, input, input methods, the clipboard.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <imm.h>
#include <ole2.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

#include "finlet/window.hpp"

namespace finlet {

namespace {

constexpr wchar_t class_name[] = L"FinletWindow";
constexpr UINT_PTR frame_timer = 1;
/* What the system puts in GetMessageExtraInfo for a mouse message made from a touch or a pen. */
constexpr LPARAM made_up_mask = 0xFFFFFF00, made_up = 0xFF515700;

std::wstring wide(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
std::string utf8(std::wstring_view s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}
/* The code points of UTF-16 text. */
std::int32_t code_points(std::wstring_view s) {
    return static_cast<std::int32_t>(std::count_if(s.begin(), s.end(), [](wchar_t c) { return !IS_LOW_SURROGATE(c); }));
}

/* Physical keys: PC scan codes (set 1), and the ones with the E0 prefix. */
Key key_of(unsigned scan, bool extended) noexcept {
    if (extended) {
        switch (scan) {
        case 0x1C: return Key::kp_enter;
        case 0x1D: return Key::right_ctrl;
        case 0x35: return Key::kp_divide;
        case 0x37: return Key::print_screen;
        case 0x38: return Key::right_alt;
        case 0x45: return Key::num_lock;
        case 0x46: return Key::pause;       // with Ctrl
        case 0x47: return Key::home;
        case 0x48: return Key::up;
        case 0x49: return Key::page_up;
        case 0x4B: return Key::left;
        case 0x4D: return Key::right;
        case 0x4F: return Key::end;
        case 0x50: return Key::down;
        case 0x51: return Key::page_down;
        case 0x52: return Key::insert;
        case 0x53: return Key::delete_;
        case 0x5B: return Key::left_super;
        case 0x5C: return Key::right_super;
        case 0x5D: return Key::application;
        default: return Key::unknown;
        }
    }
    static constexpr Key plain[] = {
        Key::unknown, Key::escape, Key::digit1, Key::digit2, Key::digit3, Key::digit4, Key::digit5, Key::digit6,
        Key::digit7, Key::digit8, Key::digit9, Key::digit0, Key::minus, Key::equals, Key::backspace, Key::tab,
        Key::q, Key::w, Key::e, Key::r, Key::t, Key::y, Key::u, Key::i, Key::o, Key::p, Key::left_bracket,
        Key::right_bracket, Key::enter, Key::left_ctrl, Key::a, Key::s, Key::d, Key::f, Key::g, Key::h, Key::j,
        Key::k, Key::l, Key::semicolon, Key::apostrophe, Key::grave, Key::left_shift, Key::backslash, Key::z,
        Key::x, Key::c, Key::v, Key::b, Key::n, Key::m, Key::comma, Key::period, Key::slash, Key::right_shift,
        Key::kp_multiply, Key::left_alt, Key::space, Key::caps_lock, Key::f1, Key::f2, Key::f3, Key::f4, Key::f5,
        Key::f6, Key::f7, Key::f8, Key::f9, Key::f10, Key::pause, Key::scroll_lock, Key::kp_7, Key::kp_8,
        Key::kp_9, Key::kp_minus, Key::kp_4, Key::kp_5, Key::kp_6, Key::kp_plus, Key::kp_1, Key::kp_2, Key::kp_3,
        Key::kp_0, Key::kp_period, Key::print_screen, Key::unknown, Key::backslash, Key::f11, Key::f12};
    static_assert(std::size(plain) == 0x59);
    if (scan < std::size(plain)) return plain[scan];
    if (scan >= 0x64 && scan <= 0x6E) return static_cast<Key>(static_cast<int>(Key::f13) + static_cast<int>(scan) - 0x64);
    switch (scan) {
    case 0x76: return Key::f24;
    case 0x70: return Key::international2;   // kana
    case 0x73: return Key::international1;   // ro
    case 0x79: return Key::international4;   // henkan
    case 0x7B: return Key::international5;   // muhenkan
    case 0x7D: return Key::international3;   // yen
    case 0x71: case 0xF1: return Key::lang2;
    case 0x72: case 0xF2: return Key::lang1;
    default: return Key::unknown;
    }
}

std::uint16_t modifiers() noexcept {
    auto down = [](int vk) { return (GetKeyState(vk) & 0x8000) != 0; };
    std::uint16_t m = mod_none;
    if (down(VK_SHIFT)) m |= mod_shift;
    if (down(VK_CONTROL)) m |= mod_ctrl | mod_primary;
    if (down(VK_MENU)) m |= mod_alt;
    if (down(VK_LWIN) || down(VK_RWIN)) m |= mod_super;
    return m;
}

LPCWSTR system_cursor(Cursor c) noexcept {
    switch (c) {
    case Cursor::text: return IDC_IBEAM;
    case Cursor::pointer: return IDC_HAND;
    case Cursor::crosshair: return IDC_CROSS;
    case Cursor::move: return IDC_SIZEALL;
    case Cursor::not_allowed: return IDC_NO;
    case Cursor::wait: return IDC_WAIT;
    case Cursor::progress: return IDC_APPSTARTING;
    case Cursor::resize_ew: return IDC_SIZEWE;
    case Cursor::resize_ns: return IDC_SIZENS;
    case Cursor::resize_nwse: return IDC_SIZENWSE;
    case Cursor::resize_nesw: return IDC_SIZENESW;
    default: return IDC_ARROW;
    }
}

template <class T>
struct ComPtr {
    T *p = nullptr;
    ComPtr() = default;
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    ~ComPtr() { if (p) p->Release(); }
    T *operator->() const noexcept { return p; }
};

class Win32;

/* What a window tells the system about files dragged over it. */
class DropTarget final : public IDropTarget {
public:
    DropTarget(Win32 &system, WindowId window) noexcept : system_(system), window_(window) {}
    virtual ~DropTarget() = default;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        const bool known = id == IID_IUnknown || id == IID_IDropTarget;
        *out = known ? this : nullptr;
        if (known) AddRef();
        return known ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --count_;
        if (left == 0) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *data, DWORD keys, POINTL at, DWORD *effect) override;
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL at, DWORD *effect) override;
    HRESULT STDMETHODCALLTYPE DragLeave() override;
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *data, DWORD keys, POINTL at, DWORD *effect) override;

private:
    Win32 &system_;    // (it takes the target from the window before it goes)
    WindowId window_;
    ULONG count_ = 1;
    bool files_ = false;
    POINTL at_{};
};

class Win32 final : public WindowSystem {
public:
    Win32();
    ~Win32() override;
    bool usable() const noexcept { return class_ != 0; }

    bool open(const WindowDesc &desc) override;
    bool poll(Event &out) override;
    bool wait(double seconds) override;
    double now() const override;
    void set_frame(Frame frame, void *user) override { frame_ = frame; frame_user_ = user; }
    basic::Vec2 window_size(WindowId window) const override;
    float window_scale(WindowId window) const override;
    Pixels framebuffer_size(WindowId window) const override;
    bool window_shown(WindowId window) const override;
    bool reduced_motion() const override {
        BOOL on = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
        return !on;
    }
    NativeWindow native(WindowId window) const override;
    Vector<std::string> ask_files(const FileDialog &dialog) override;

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

    /* From a window's DropTarget; the point is on the screen. */
    void files(WindowId window, EventType type, POINTL at, std::string paths = {});

private:
    struct Win {
        WindowId id = 0;
        HWND hwnd = nullptr;
        WindowId parent = 0;
        bool popup = false;
        POINT origin{0, 0};    // its top-left corner on the screen, as of the last move
        float scale = 1.0f;
        Cursor cursor = Cursor::arrow;
        bool inside = false;          // the mouse is
        unsigned buttons = 0;         // of the mouse, held: a bit each
        bool minimized = false;
        bool text_input = false;
        TextInputKind text_kind = TextInputKind::text;
        basic::Rect caret;
        bool composing = false;
        wchar_t high = 0;             // the first half of a character
    };

    static LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handle(Win &w, UINT msg, WPARAM wp, LPARAM lp);

    Win *find(WindowId id) noexcept;
    const Win *find(WindowId id) const noexcept;
    WindowId make(const WindowDesc &desc, WindowId id);
    void remove(HWND hwnd);

    Event event(const Win &w, EventType type) const;
    basic::Vec2 logical(const Win &w, POINT p) const noexcept {
        return {static_cast<float>(p.x) / w.scale, static_cast<float>(p.y) / w.scale};
    }
    void mouse(Win &w, EventType type, PointerButton button, LPARAM lp);
    void leave(Win &w);
    void move_popups(Win &w);
    void release_buttons(Win &w);
    bool pointer(Win &w, UINT msg, WPARAM wp);
    void key(Win &w, bool down, WPARAM wp, LPARAM lp);
    void character(Win &w, wchar_t c);
    void compose(Win &w, LPARAM what);
    void place_input_method(Win &w);
    void set_text_input(Win &w, bool on);
    void resized(Win &w);

    ATOM class_ = 0;
    HINSTANCE instance_ = nullptr;
    LARGE_INTEGER frequency_{};
    DWORD thread_ = 0;
    std::atomic<HWND> main_{nullptr};
    Vector<std::unique_ptr<Win>> windows_;
    WindowId next_ = 1;
    Vector<Event> events_;
    std::size_t read_ = 0;           // events_ before it were given
    Vector<std::pair<UINT32, std::uint64_t>> pointers_;    // the system's id, Finlet's
    std::uint64_t next_pointer_ = 1;
    Frame frame_ = nullptr;
    void *frame_user_ = nullptr;
    int modal_ = 0;                  // the system's own loops that run
    bool in_frame_ = false;
    bool ole_ = false;               // files may be dropped
};

Win32 *the = nullptr;    // the window procedure's, for messages while a window is made

Win32::Win32() {
    if (the) return;
    // Real pixels on every screen, also when a window moves to one of another scale.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    instance_ = GetModuleHandleW(nullptr);
    thread_ = GetCurrentThreadId();
    QueryPerformanceFrequency(&frequency_);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = &procedure;
    wc.hInstance = instance_;
    wc.hCursor = nullptr;
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = class_name;
    class_ = RegisterClassExW(&wc);
    if (!class_) return;
    the = this;
    ole_ = SUCCEEDED(OleInitialize(nullptr));
}

Win32::~Win32() {
    if (!class_) return;
    while (!windows_.empty()) DestroyWindow(windows_.back()->hwnd);
    UnregisterClassW(class_name, instance_);
    if (ole_) OleUninitialize();
    the = nullptr;
}

double Win32::now() const {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) / static_cast<double>(frequency_.QuadPart);
}

Win32::Win *Win32::find(WindowId id) noexcept {
    for (auto &w : windows_)
        if (w->id == id) return w.get();
    return nullptr;
}
const Win32::Win *Win32::find(WindowId id) const noexcept { return const_cast<Win32 *>(this)->find(id); }

Event Win32::event(const Win &w, EventType type) const {
    Event e;
    e.type = type;
    e.window = w.id;
    e.time = now();
    return e;
}

// ---- windows ----

bool Win32::open(const WindowDesc &desc) {
    if (find(0)) return false;
    make(desc, 0);
    return find(0) != nullptr;
}

WindowId Win32::create_window(const WindowDesc &desc) {
    if (desc.popup && !find(desc.parent)) return 0;
    WindowId id = make(desc, next_);
    if (id) ++next_;
    return id;
}

WindowId Win32::make(const WindowDesc &desc, WindowId id) {
    Win *parent = id == 0 ? nullptr : find(desc.parent);
    DWORD style = WS_CLIPCHILDREN | WS_CLIPSIBLINGS, extended = 0;
    if (desc.popup) {
        style |= WS_POPUP;
        extended |= WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST;
    } else if (!desc.decorated) {
        style |= WS_POPUP | (desc.resizable ? WS_THICKFRAME : 0);
    } else {
        style |= WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | (desc.tool ? 0 : WS_MINIMIZEBOX);
        if (desc.resizable) style |= WS_THICKFRAME | (desc.tool ? 0 : WS_MAXIMIZEBOX);
    }
    if (desc.tool && !desc.popup) extended |= WS_EX_TOOLWINDOW;
    // The scale of the screen it opens on: its parent's, or the main one's until it is made.
    UINT dpi = parent ? GetDpiForWindow(parent->hwnd) : GetDpiForSystem();
    float scale = static_cast<float>(dpi) / 96.0f;
    auto px = [&](float v) { return static_cast<int>(std::lround(std::clamp(v, -30000.0f, 30000.0f) * scale)); };
    auto outer = [&](UINT at) {
        float s = static_cast<float>(at) / 96.0f;
        RECT r{0, 0, std::max(1L, std::lround(desc.rect.w * s)), std::max(1L, std::lround(desc.rect.h * s))};
        AdjustWindowRectExForDpi(&r, style, FALSE, extended, at);
        return r;
    };
    RECT r = outer(dpi);
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (parent) {
        POINT at{px(desc.rect.x), px(desc.rect.y)};
        ClientToScreen(parent->hwnd, &at);
        x = at.x;
        y = at.y;
    } else if (desc.rect.x != 0.0f || desc.rect.y != 0.0f) {
        x = px(desc.rect.x) + r.left;
        y = px(desc.rect.y) + r.top;
    } else if (style & WS_POPUP) {
        x = y = 0;
    }
    auto w = std::make_unique<Win>();
    w->id = id;
    w->parent = desc.parent;
    w->popup = desc.popup;
    w->scale = scale;
    Win *made = w.get();
    windows_.push_back(std::move(w));
    HWND owner = parent && (desc.popup || desc.tool || desc.parent != 0) ? parent->hwnd : nullptr;
    HWND hwnd = CreateWindowExW(extended, class_name, wide(desc.title).c_str(), style, x, y, r.right - r.left,
                                r.bottom - r.top, owner, nullptr, instance_, made);
    if (!hwnd) {
        std::erase_if(windows_, [made](const auto &p) { return p.get() == made; });
        return 0;
    }
    if (id == 0) main_ = hwnd;
    if (UINT real = GetDpiForWindow(hwnd); real != dpi && !desc.popup) {
        made->scale = static_cast<float>(real) / 96.0f;
        RECT o = outer(real);
        SetWindowPos(hwnd, nullptr, 0, 0, o.right - o.left, o.bottom - o.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (ole_ && !desc.popup) {
        auto *target = new DropTarget(*this, id);
        RegisterDragDrop(hwnd, target);
        target->Release();    // (the system keeps it)
    }
    // Text input is off until a text field asks for it.
    ImmAssociateContextEx(hwnd, nullptr, 0);
    ShowWindow(hwnd, desc.popup ? SW_SHOWNOACTIVATE : SW_SHOW);
    return id;
}

void Win32::remove(HWND hwnd) {
    if (main_ == hwnd) main_ = nullptr;
    std::erase_if(windows_, [hwnd](const auto &w) { return w->hwnd == hwnd; });
}

void Win32::destroy_window(WindowId window) {
    if (window == 0 || !find(window)) return;
    // (The system closes a window's own windows with it; those of window 0 name no owner.)
    for (;;) {
        auto child = std::find_if(windows_.begin(), windows_.end(),
                                  [window](const auto &w) { return w->id != 0 && w->parent == window; });
        if (child == windows_.end()) break;
        destroy_window((*child)->id);
    }
    if (Win *w = find(window)) DestroyWindow(w->hwnd);
    events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(read_));
    read_ = 0;
    std::erase_if(events_, [window](const Event &e) { return e.window == window; });
}

basic::Vec2 Win32::window_size(WindowId window) const {
    const Win *w = find(window);
    if (!w) return {};
    Pixels p = framebuffer_size(window);
    return {static_cast<float>(p.width) / w->scale, static_cast<float>(p.height) / w->scale};
}
float Win32::window_scale(WindowId window) const {
    const Win *w = find(window);
    return w ? w->scale : 1.0f;
}
WindowSystem::Pixels Win32::framebuffer_size(WindowId window) const {
    const Win *w = find(window);
    RECT r{};
    if (!w || !GetClientRect(w->hwnd, &r)) return {};
    return {static_cast<std::uint32_t>(r.right), static_cast<std::uint32_t>(r.bottom)};
}
bool Win32::window_shown(WindowId window) const {
    const Win *w = find(window);
    return w && IsWindowVisible(w->hwnd) && !IsIconic(w->hwnd);
}
NativeWindow Win32::native(WindowId window) const {
    const Win *w = find(window);
    if (!w) return {};
    return {NativeWindow::Kind::win32, w->hwnd, instance_};
}

void Win32::set_window_rect(WindowId window, basic::Rect rect) {
    Win *w = find(window);
    if (!w) return;
    const Win *parent = window == 0 ? nullptr : find(w->parent);
    float at = parent ? parent->scale : w->scale;
    POINT p{std::lround(rect.x * at), std::lround(rect.y * at)};
    if (parent) ClientToScreen(parent->hwnd, &p);
    auto style = static_cast<DWORD>(GetWindowLongPtrW(w->hwnd, GWL_STYLE));
    auto extended = static_cast<DWORD>(GetWindowLongPtrW(w->hwnd, GWL_EXSTYLE));
    RECT r{p.x, p.y, p.x + std::max(1L, std::lround(rect.w * w->scale)),
           p.y + std::max(1L, std::lround(rect.h * w->scale))};
    AdjustWindowRectExForDpi(&r, style, FALSE, extended, GetDpiForWindow(w->hwnd));
    SetWindowPos(w->hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

void Win32::set_window_title(WindowId window, std::string_view title) {
    if (Win *w = find(window)) SetWindowTextW(w->hwnd, wide(title).c_str());
}

void Win32::focus_window(WindowId window) {
    Win *w = find(window);
    if (!w || w->popup) return;
    if (IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
    SetForegroundWindow(w->hwnd);
    SetFocus(w->hwnd);
}

basic::Rect Win32::work_area(WindowId window) {
    Win *w = find(window);
    if (!w) return {};
    MONITORINFO info{};
    info.cbSize = sizeof info;
    POINT origin{0, 0};
    if (!GetMonitorInfoW(MonitorFromWindow(w->hwnd, MONITOR_DEFAULTTONEAREST), &info) ||
        !ClientToScreen(w->hwnd, &origin)) {
        basic::Vec2 size = window_size(window);
        return {0.0f, 0.0f, size.x, size.y};
    }
    basic::Vec2 a = logical(*w, {info.rcWork.left - origin.x, info.rcWork.top - origin.y});
    basic::Vec2 b = logical(*w, {info.rcWork.right - origin.x, info.rcWork.bottom - origin.y});
    return {a.x, a.y, b.x - a.x, b.y - a.y};
}

bool Win32::map_point(WindowId from, WindowId to, basic::Vec2 &at) {
    const Win *a = find(from), *b = find(to);
    if (!a || !b) return false;
    auto px = [a](float v) { return std::lround(std::clamp(v, -30000.0f, 30000.0f) * a->scale); };
    POINT p{px(at.x), px(at.y)};
    if (!ClientToScreen(a->hwnd, &p) || !ScreenToClient(b->hwnd, &p)) return false;
    at = logical(*b, p);
    return true;
}

/* A window moved: its popups go with it. */
void Win32::move_popups(Win &w) {
    if (IsIconic(w.hwnd)) return;
    POINT at{0, 0};
    ClientToScreen(w.hwnd, &at);
    const POINT by{at.x - w.origin.x, at.y - w.origin.y};
    w.origin = at;
    if (by.x == 0 && by.y == 0) return;
    Vector<HWND> popups;    // (moving one may come back here)
    for (const auto &p : windows_)
        if (p->popup && p->parent == w.id && p.get() != &w) popups.push_back(p->hwnd);
    for (HWND p : popups) {
        RECT r{};
        GetWindowRect(p, &r);
        SetWindowPos(p, nullptr, r.left + by.x, r.top + by.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

// ---- the loop ----

bool Win32::poll(Event &out) {
    if (read_ == events_.size()) {
        events_.clear();
        read_ = 0;
        // (In one of the system's loops, that loop gives out the messages.)
        MSG msg;
        while (modal_ == 0 && events_.empty() && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (events_.empty()) return false;
    }
    out = std::move(events_[read_++]);
    return true;
}

bool Win32::wait(double seconds) {
    if (read_ < events_.size() || modal_ > 0) return true;
    DWORD ms = seconds < 0.0 ? INFINITE : static_cast<DWORD>(std::min(std::ceil(seconds * 1000.0), 1.0e9));
    MsgWaitForMultipleObjectsEx(0, nullptr, ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    return true;
}

void Win32::wake() {
    if (HWND main = main_) PostMessageW(main, WM_NULL, 0, 0);
    else PostThreadMessageW(thread_, WM_NULL, 0, 0);
}

LRESULT CALLBACK Win32::procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto *w = static_cast<Win *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        w->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w));
    }
    auto *w = reinterpret_cast<Win *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!w || !the) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_DESTROY && the->ole_) RevokeDragDrop(hwnd);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        the->remove(hwnd);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return the->handle(*w, msg, wp, lp);
}

void Win32::resized(Win &w) {
    Event e = event(w, EventType::window_resize);
    e.size = window_size(w.id);
    events_.push_back(e);
}

LRESULT Win32::handle(Win &w, UINT msg, WPARAM wp, LPARAM lp) {
    HWND hwnd = w.hwnd;
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        ValidateRect(hwnd, nullptr);
        events_.push_back(event(w, EventType::window_restore));
        return 0;
    case WM_CLOSE:
        events_.push_back(event(w, EventType::window_close));
        return 0;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            w.minimized = true;
            events_.push_back(event(w, EventType::window_minimize));
            return 0;
        }
        if (w.minimized) {
            w.minimized = false;
            events_.push_back(event(w, EventType::window_restore));
        }
        resized(w);
        return 0;
    case WM_MOVE: {
        Event e = event(w, EventType::window_move);
        e.pos = logical(w, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        events_.push_back(e);
        move_popups(w);
        return 0;
    }
    case WM_DPICHANGED: {
        w.scale = static_cast<float>(LOWORD(wp)) / 96.0f;
        Event e = event(w, EventType::window_scale);
        e.scale = w.scale;
        events_.push_back(e);
        const RECT &r = *reinterpret_cast<const RECT *>(lp);
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        resized(w);
        return 0;
    }
    case WM_ENTERSIZEMOVE:
    case WM_ENTERMENULOOP:
        // The system's own loop runs until the user lets go: draw from a timer.
        ++modal_;
        SetTimer(hwnd, frame_timer, USER_TIMER_MINIMUM, nullptr);
        return 0;
    case WM_EXITSIZEMOVE:
    case WM_EXITMENULOOP:
        if (modal_ > 0) --modal_;
        KillTimer(hwnd, frame_timer);
        return 0;
    case WM_TIMER:
        if (wp == frame_timer && frame_ && !in_frame_ && modal_ > 0) {
            in_frame_ = true;
            frame_(frame_user_);
            in_frame_ = false;
        }
        return 0;
    case WM_SETFOCUS:
        events_.push_back(event(w, EventType::window_focus));
        return 0;
    case WM_KILLFOCUS:
        events_.push_back(event(w, EventType::window_blur));
        return 0;
    case WM_MOUSEACTIVATE:
        if (w.popup) return MA_NOACTIVATE;
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(w.cursor == Cursor::hidden ? nullptr : LoadCursorW(nullptr, system_cursor(w.cursor)));
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE:
        mouse(w, EventType::pointer_move, PointerButton::none, lp);
        return 0;
    case WM_MOUSELEAVE:
        leave(w);
        return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: case WM_XBUTTONUP: {
        bool down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN;
        PointerButton b = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP   ? PointerButton::left
                          : msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP ? PointerButton::right
                          : msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP ? PointerButton::middle
                          : GET_XBUTTON_WPARAM(wp) == XBUTTON1           ? PointerButton::x1
                                                                         : PointerButton::x2;
        mouse(w, down ? EventType::pointer_down : EventType::pointer_up, b, lp);
        return msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP ? TRUE : 0;
    }
    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lp) != hwnd) release_buttons(w);
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        Event e = event(w, EventType::wheel);
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        e.pos = logical(w, p);
        int turn = GET_WHEEL_DELTA_WPARAM(wp);
        // (In lines, as the user set how many a notch is; a "page" is as three.)
        UINT lines = 3;
        SystemParametersInfoW(msg == WM_MOUSEWHEEL ? SPI_GETWHEELSCROLLLINES : SPI_GETWHEELSCROLLCHARS, 0, &lines, 0);
        if (lines > 100) lines = 3;
        float by = static_cast<float>(turn) / WHEEL_DELTA * static_cast<float>(lines) / 3.0f;
        (msg == WM_MOUSEWHEEL ? e.delta.y : e.delta.x) = by;
        e.precise = turn % WHEEL_DELTA != 0;
        e.mods = modifiers();
        events_.push_back(e);
        return 0;
    }
    case WM_POINTERDOWN: case WM_POINTERUP: case WM_POINTERUPDATE: case WM_POINTERLEAVE:
    case WM_POINTERCAPTURECHANGED:
        if (pointer(w, msg, wp)) return 0;
        break;

    case WM_KEYDOWN:
    case WM_KEYUP:
        key(w, msg == WM_KEYDOWN, wp, lp);
        return 0;
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        key(w, msg == WM_SYSKEYDOWN, wp, lp);
        // The system keeps Alt+F4 and Alt+Space. Alt or F10 alone would stop the program's
        // loop for a menu that the window does not have.
        if (wp == VK_F4 || wp == VK_SPACE) break;
        return 0;
    case WM_SYSCHAR:
        if (wp == VK_SPACE) break;
        return 0;
    case WM_CHAR:
        character(w, static_cast<wchar_t>(wp));
        return 0;
    case WM_UNICHAR:
        return wp == UNICODE_NOCHAR ? TRUE : FALSE;

    case WM_IME_SETCONTEXT:
        // The text field shows the text that is composed; the system keeps the rest.
        return DefWindowProcW(hwnd, msg, wp, lp & ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW));
    case WM_IME_STARTCOMPOSITION:
        w.composing = true;
        place_input_method(w);
        return 0;
    case WM_IME_COMPOSITION:
        compose(w, lp);
        return 0;
    case WM_IME_ENDCOMPOSITION:
        if (w.composing) {
            w.composing = false;
            events_.push_back(event(w, EventType::composition));
        }
        return 0;
    case WM_IME_CHAR:
        return 0;    // (the result came with WM_IME_COMPOSITION)
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---- pointers ----

void Win32::mouse(Win &w, EventType type, PointerButton button, LPARAM lp) {
    if ((GetMessageExtraInfo() & made_up_mask) == made_up) return;    // a finger's or pen's: it came already
    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    if (!w.inside) {
        w.inside = true;
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, w.hwnd, 0};
        TrackMouseEvent(&track);
        Event e = event(w, EventType::pointer_enter);
        e.pos = logical(w, p);
        events_.push_back(e);
    }
    unsigned bit = 1u << static_cast<unsigned>(button);
    if (type == EventType::pointer_down) {
        // While a button is held the moves come here, wherever the mouse is.
        if (w.buttons == 0) SetCapture(w.hwnd);
        w.buttons |= bit;
    } else if (type == EventType::pointer_up) {
        if (!(w.buttons & bit)) return;
        w.buttons &= ~bit;
    }
    Event e = event(w, type);
    e.pos = logical(w, p);
    e.button = button;
    e.mods = modifiers();
    e.pressure = w.buttons ? 1.0f : 0.0f;
    events_.push_back(e);
    if (type == EventType::pointer_up && w.buttons == 0 && GetCapture() == w.hwnd) ReleaseCapture();
}

void Win32::leave(Win &w) {
    if (!w.inside) return;
    w.inside = false;
    events_.push_back(event(w, EventType::pointer_leave));
}

/* The system took the mouse (another program came to the front). */
void Win32::release_buttons(Win &w) {
    if (w.buttons == 0) return;
    w.buttons = 0;
    events_.push_back(event(w, EventType::pointer_cancel));
}

bool Win32::pointer(Win &w, UINT msg, WPARAM wp) {
    UINT32 id = GET_POINTERID_WPARAM(wp);
    POINTER_INPUT_TYPE type = PT_POINTER;
    if (!GetPointerType(id, &type) || (type != PT_TOUCH && type != PT_PEN)) return false;
    PointerKind kind = type == PT_PEN ? PointerKind::pen : PointerKind::touch;

    auto known = std::find_if(pointers_.begin(), pointers_.end(), [id](const auto &p) { return p.first == id; });
    auto end = [&](EventType how) {
        if (known == pointers_.end()) return;
        Event e = event(w, how);
        e.pointer = known->second;
        e.kind = kind;
        events_.push_back(e);
        pointers_.erase(known);
    };
    if (msg == WM_POINTERLEAVE) {
        // (A finger that lifted went with its pointer_up.)
        end(EventType::pointer_leave);
        return true;
    }
    if (msg == WM_POINTERCAPTURECHANGED) {
        end(EventType::pointer_cancel);
        return true;
    }
    if (known == pointers_.end()) {
        pointers_.push_back({id, next_pointer_++});
        known = pointers_.end() - 1;
    }

    auto fill = [&](const POINTER_INFO &info, float pressure) {
        Event e = event(w, EventType::pointer_move);
        // Pens report finer than pixels: the screen's position in 0.01 mm, scaled to it.
        POINT at = info.ptPixelLocation;
        RECT device{}, display{};
        float fx = 0.0f, fy = 0.0f;
        if (GetPointerDeviceRects(info.sourceDevice, &device, &display) && device.right > device.left &&
            device.bottom > device.top) {
            float x = static_cast<float>(display.left) +
                      static_cast<float>(info.ptHimetricLocation.x - device.left) *
                          static_cast<float>(display.right - display.left) / static_cast<float>(device.right - device.left);
            float y = static_cast<float>(display.top) +
                      static_cast<float>(info.ptHimetricLocation.y - device.top) *
                          static_cast<float>(display.bottom - display.top) / static_cast<float>(device.bottom - device.top);
            if (std::fabs(x - static_cast<float>(at.x)) <= 1.5f && std::fabs(y - static_cast<float>(at.y)) <= 1.5f) {
                fx = x - static_cast<float>(at.x);
                fy = y - static_cast<float>(at.y);
            }
        }
        ScreenToClient(w.hwnd, &at);
        e.pos = {(static_cast<float>(at.x) + fx) / w.scale, (static_cast<float>(at.y) + fy) / w.scale};
        e.pointer = known->second;
        e.kind = kind;
        e.mods = modifiers();
        e.pressure = pressure;
        // (Each point of a stroke at its own time.)
        if (LARGE_INTEGER t; info.PerformanceCount != 0) {
            t.QuadPart = static_cast<LONGLONG>(info.PerformanceCount);
            e.time = static_cast<double>(t.QuadPart) / static_cast<double>(frequency_.QuadPart);
        }
        return e;
    };
    auto pen_pressure = [](const POINTER_PEN_INFO &p) {
        bool touches = (p.pointerInfo.pointerFlags & POINTER_FLAG_INCONTACT) != 0;
        if (!(p.penMask & PEN_MASK_PRESSURE)) return touches ? 1.0f : 0.0f;
        return static_cast<float>(p.pressure) / 1024.0f;
    };

    Event last;
    bool have = false;
    PointerButton button = PointerButton::left;
    if (type == PT_PEN) {
        // Every point since the last message, for a stroke that keeps its shape.
        UINT32 count = 0;
        if (msg == WM_POINTERUPDATE && GetPointerPenInfoHistory(id, &count, nullptr) && count > 1) {
            Vector<POINTER_PEN_INFO> points(count);
            if (GetPointerPenInfoHistory(id, &count, points.data()))
                for (UINT32 i = count; i-- > 1;) events_.push_back(fill(points[i].pointerInfo, pen_pressure(points[i])));
        }
        POINTER_PEN_INFO info{};
        if (GetPointerPenInfo(id, &info)) {
            last = fill(info.pointerInfo, pen_pressure(info));
            // The barrel button makes a press the right button's.
            if (info.pointerInfo.ButtonChangeType == POINTER_CHANGE_SECONDBUTTON_DOWN ||
                info.pointerInfo.ButtonChangeType == POINTER_CHANGE_SECONDBUTTON_UP)
                button = PointerButton::right;
            have = true;
        }
    } else {
        POINTER_INFO info{};
        if (GetPointerInfo(id, &info)) {
            last = fill(info, (info.pointerFlags & POINTER_FLAG_INCONTACT) ? 1.0f : 0.0f);
            have = true;
        }
    }
    if (!have) return true;
    if (msg == WM_POINTERDOWN || msg == WM_POINTERUP) {
        last.type = msg == WM_POINTERDOWN ? EventType::pointer_down : EventType::pointer_up;
        last.button = button;
        if (msg == WM_POINTERDOWN && w.popup == false) SetFocus(w.hwnd);
    }
    events_.push_back(last);
    if (msg == WM_POINTERUP && kind == PointerKind::touch) pointers_.erase(known);
    return true;
}

// ---- files dragged over a window ----

void Win32::files(WindowId window, EventType type, POINTL at, std::string paths) {
    const Win *w = find(window);
    if (!w) return;
    POINT p{at.x, at.y};
    ScreenToClient(w->hwnd, &p);
    Event e = event(*w, type);
    e.pos = logical(*w, p);
    e.mods = modifiers();
    e.text = std::move(paths);
    events_.push_back(std::move(e));
}

FORMATETC files_format() noexcept { return {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }

HRESULT DropTarget::DragEnter(IDataObject *data, DWORD keys, POINTL at, DWORD *effect) {
    FORMATETC format = files_format();
    files_ = data && data->QueryGetData(&format) == S_OK;
    at_ = {at.x - 1, at.y};    // (so that it counts as a move)
    return DragOver(keys, at, effect);
}
HRESULT DropTarget::DragOver(DWORD, POINTL at, DWORD *effect) {
    *effect = !files_ ? DROPEFFECT_NONE : *effect & DROPEFFECT_COPY ? DROPEFFECT_COPY : *effect & DROPEFFECT_LINK;
    // (It is called all the time, also when nothing moves.)
    if (files_ && (at.x != at_.x || at.y != at_.y)) system_.files(window_, EventType::files_over, at);
    at_ = at;
    return S_OK;
}
HRESULT DropTarget::DragLeave() {
    if (files_) system_.files(window_, EventType::files_leave, at_);
    files_ = false;
    return S_OK;
}
HRESULT DropTarget::Drop(IDataObject *data, DWORD keys, POINTL at, DWORD *effect) {
    if (!files_ || !data) {
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }
    DragOver(keys, at, effect);
    files_ = false;
    std::string paths;
    FORMATETC format = files_format();
    STGMEDIUM medium{};
    if (SUCCEEDED(data->GetData(&format, &medium))) {
        auto *drop = static_cast<HDROP>(medium.hGlobal);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            std::wstring path(DragQueryFileW(drop, i, nullptr, 0), L'\0');
            DragQueryFileW(drop, i, path.data(), static_cast<UINT>(path.size() + 1));
            if (i > 0) paths += '\n';
            paths += utf8(path);
        }
        ReleaseStgMedium(&medium);
    }
    const EventType type = paths.empty() ? EventType::files_leave : EventType::files_drop;
    system_.files(window_, type, at, std::move(paths));
    return S_OK;
}

// ---- keys and text ----

void Win32::key(Win &w, bool down, WPARAM wp, LPARAM lp) {
    // An input method used the key: only what it makes of it counts.
    if (wp == VK_PROCESSKEY || wp == VK_PACKET) return;
    unsigned scan = static_cast<unsigned>(lp >> 16 & 0xFF);
    bool extended = (lp >> 24 & 1) != 0;
    if (scan == 0) {    // made by a program without one
        UINT code = MapVirtualKeyW(static_cast<UINT>(wp), MAPVK_VK_TO_VSC_EX);
        scan = code & 0xFF;
        extended = (code & 0xFF00) == 0xE000;
    }
    Event e = event(w, down ? EventType::key_down : EventType::key_up);
    e.key = wp == VK_PAUSE ? Key::pause : wp == VK_NUMLOCK ? Key::num_lock : key_of(scan, extended);
    // The top bit marks an accent that waits for its letter.
    UINT c = MapVirtualKeyW(static_cast<UINT>(wp), MAPVK_VK_TO_CHAR) & 0x7FFFFFFF;
    if (c >= 0x20 && c != 0x7F) {
        auto low = static_cast<wchar_t>(c);
        CharLowerBuffW(&low, 1);
        e.codepoint = static_cast<char32_t>(low);
    }
    e.mods = modifiers();
    e.repeat = down && (lp >> 30 & 1) != 0;
    events_.push_back(e);
}

void Win32::character(Win &w, wchar_t c) {
    std::wstring s;
    if (IS_HIGH_SURROGATE(c)) {
        w.high = c;
        return;
    }
    if (IS_LOW_SURROGATE(c)) {
        if (!w.high) return;
        s += w.high;
    }
    w.high = 0;
    s += c;
    // Enter, Backspace, Ctrl+A and so on are keys, not text.
    if (!w.text_input || c < 0x20 || c == 0x7F) return;
    Event e = event(w, EventType::text);
    e.text = utf8(s);
    events_.push_back(e);
}

void Win32::compose(Win &w, LPARAM what) {
    HIMC context = ImmGetContext(w.hwnd);
    if (!context) return;
    auto string = [&](DWORD which) {
        LONG bytes = ImmGetCompositionStringW(context, which, nullptr, 0);
        std::wstring s(bytes > 0 ? static_cast<std::size_t>(bytes) / sizeof(wchar_t) : 0, L'\0');
        if (!s.empty()) ImmGetCompositionStringW(context, which, s.data(), static_cast<DWORD>(bytes));
        return s;
    };
    if (what & GCS_RESULTSTR) {
        if (std::wstring s = string(GCS_RESULTSTR); !s.empty()) {
            // What was composed is now text: the field stops showing it first.
            events_.push_back(event(w, EventType::composition));
            Event e = event(w, EventType::text);
            e.text = utf8(s);
            events_.push_back(e);
        }
    }
    if (what & GCS_COMPSTR) {
        std::wstring s = string(GCS_COMPSTR);
        Event e = event(w, EventType::composition);
        e.text = utf8(s);
        std::size_t cursor = s.size();
        if (LONG at = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0); at >= 0)
            cursor = std::min(s.size(), static_cast<std::size_t>(at));
        // The part being converted, if there is one.
        Vector<std::uint8_t> marks(s.size(), ATTR_INPUT);
        LONG n = ImmGetCompositionStringW(context, GCS_COMPATTR, nullptr, 0);
        if (n > 0 && static_cast<std::size_t>(n) == s.size())
            ImmGetCompositionStringW(context, GCS_COMPATTR, marks.data(), static_cast<DWORD>(n));
        auto target = [](std::uint8_t m) { return m == ATTR_TARGET_CONVERTED || m == ATTR_TARGET_NOTCONVERTED; };
        auto from = std::find_if(marks.begin(), marks.end(), target);
        auto to = std::find_if_not(from, marks.end(), target);
        std::wstring_view all = s;
        if (from != to) {
            auto begin = static_cast<std::size_t>(from - marks.begin());
            auto length = static_cast<std::size_t>(to - from);
            e.cursor = code_points(all.substr(0, begin));
            e.selection_length = code_points(all.substr(begin, length));
        } else {
            e.cursor = code_points(all.substr(0, cursor));
        }
        w.composing = !s.empty();
        events_.push_back(e);
    }
    ImmReleaseContext(w.hwnd, context);
    place_input_method(w);
}

void Win32::place_input_method(Win &w) {
    HIMC context = ImmGetContext(w.hwnd);
    if (!context) return;
    auto px = [&w](float v) { return static_cast<LONG>(std::lround(v * w.scale)); };
    RECT line{px(w.caret.x), px(w.caret.y), px(w.caret.x + std::max(w.caret.w, 1.0f)), px(w.caret.y + w.caret.h)};
    // The candidates go under the line of text, and never over it.
    CANDIDATEFORM candidates{};
    candidates.dwStyle = CFS_EXCLUDE;
    candidates.ptCurrentPos = {line.left, line.bottom};
    candidates.rcArea = line;
    ImmSetCandidateWindow(context, &candidates);
    COMPOSITIONFORM composition{};
    composition.dwStyle = CFS_FORCE_POSITION;
    composition.ptCurrentPos = {line.left, line.top};
    ImmSetCompositionWindow(context, &composition);
    ImmReleaseContext(w.hwnd, context);
}

void Win32::set_text_input(Win &w, bool on) {
    if (w.composing)
        if (HIMC context = ImmGetContext(w.hwnd)) {
            ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
            ImmReleaseContext(w.hwnd, context);
        }
    // (A password is typed without an input method.)
    if (on && w.text_kind != TextInputKind::password) ImmAssociateContextEx(w.hwnd, nullptr, IACE_DEFAULT);
    else ImmAssociateContextEx(w.hwnd, nullptr, 0);
    w.text_input = on;
    w.high = 0;
}

void Win32::start_text_input(WindowId window, TextInputKind kind, basic::Rect caret) {
    Win *w = find(window);
    if (!w) return;
    w->caret = caret;
    if (!w->text_input || w->text_kind != kind) {
        w->text_kind = kind;
        set_text_input(*w, true);
    }
    place_input_method(*w);
}

void Win32::stop_text_input(WindowId window) {
    Win *w = find(window);
    if (w && w->text_input) set_text_input(*w, false);
}

void Win32::set_cursor(WindowId window, Cursor cursor) {
    Win *w = find(window);
    if (!w || w->cursor == cursor) return;
    w->cursor = cursor;
    if (w->inside || w->buttons)
        SetCursor(cursor == Cursor::hidden ? nullptr : LoadCursorW(nullptr, system_cursor(cursor)));
}

// ---- the clipboard, links, files ----

/* The clipboard, while it is open. Another program may have it for a moment. */
struct OpenedClipboard {
    bool open = false;
    explicit OpenedClipboard(HWND window) {
        for (int i = 0; i < 10 && !(open = OpenClipboard(window) != FALSE); ++i) Sleep(5);
    }
    ~OpenedClipboard() {
        if (open) CloseClipboard();
    }
    OpenedClipboard(const OpenedClipboard &) = delete;
    OpenedClipboard &operator=(const OpenedClipboard &) = delete;

    static std::string get(UINT format) {
        std::string out;
        HANDLE data = GetClipboardData(format);
        if (!data) return out;
        if (auto *bytes = static_cast<const char *>(GlobalLock(data))) {
            out.assign(bytes, GlobalSize(data));
            GlobalUnlock(data);
        }
        return out;
    }
    static bool put(UINT format, const void *bytes, std::size_t size) {
        HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, size);
        if (!data) return false;
        if (void *p = GlobalLock(data)) {
            std::memcpy(p, bytes, size);
            GlobalUnlock(data);
            if (SetClipboardData(format, data)) return true;    // (it is the system's now)
        }
        GlobalFree(data);
        return false;
    }
};

/* The BMP file of a picture without a file's header (CF_DIB). */
std::string bmp_of(const std::string &dib) {
    BITMAPINFOHEADER h{};
    if (dib.size() < sizeof h) return {};
    std::memcpy(&h, dib.data(), sizeof h);
    std::uint64_t at = h.biSize;
    if (h.biSize == sizeof h && h.biCompression == BI_BITFIELDS) at += 12;
    if (h.biBitCount <= 8) at += 4 * static_cast<std::uint64_t>(h.biClrUsed ? h.biClrUsed : 1u << h.biBitCount);
    if (h.biSize < sizeof h || at >= dib.size()) return {};
    std::string out(14, '\0');
    const auto size = static_cast<std::uint32_t>(14 + dib.size()), start = static_cast<std::uint32_t>(14 + at);
    out[0] = 'B';
    out[1] = 'M';
    std::memcpy(out.data() + 2, &size, 4);
    std::memcpy(out.data() + 10, &start, 4);
    return out + dib;
}

bool Win32::request_clipboard_image(WindowId window) {
    Win *w = find(window);
    if (!w) return false;
    Event e = event(*w, EventType::clipboard_image);
    if (OpenedClipboard board(w->hwnd); board.open) {
        e.text = board.get(RegisterClipboardFormatW(L"PNG"));
        if (e.text.empty()) e.text = bmp_of(board.get(CF_DIB));
    }
    events_.push_back(std::move(e));
    return true;
}

bool Win32::set_clipboard_image(const ClipboardImage &image) {
    OpenedClipboard board(main_);
    if (!board.open) return false;
    EmptyClipboard();
    const bool png = board.put(RegisterClipboardFormatW(L"PNG"), image.png.data(), image.png.size());
    const bool dib = board.put(CF_DIB, image.bmp.data() + 14, image.bmp.size() - 14);
    return png || dib;
}

void Win32::request_clipboard_text(WindowId window) {
    Win *w = find(window);
    if (!w) return;
    Event e = event(*w, EventType::clipboard_text);
    if (OpenedClipboard board(w->hwnd); board.open) {
        if (HANDLE data = GetClipboardData(CF_UNICODETEXT))
            if (auto *text = static_cast<const wchar_t *>(GlobalLock(data))) {
                std::wstring_view all(text, wcsnlen(text, GlobalSize(data) / sizeof(wchar_t)));
                e.text = utf8(all);
                std::erase(e.text, '\r');
                GlobalUnlock(data);
            }
    }
    events_.push_back(std::move(e));
}

void Win32::set_clipboard_text(std::string_view text) {
    std::string lines;    // Windows' lines end with \r\n
    for (char c : text) {
        if (c == '\n') lines += '\r';
        if (c != '\r') lines += c;
    }
    std::wstring s = wide(lines);
    OpenedClipboard board(main_);
    if (!board.open) return;
    EmptyClipboard();
    board.put(CF_UNICODETEXT, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
}

bool Win32::open_url(std::string_view url) {
    if (!is_link(url)) return false;
    auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return result > 32;
}

Vector<std::string> Win32::ask_files(const FileDialog &dialog) {
    using Ask = FileDialog::Ask;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(com) && com != RPC_E_CHANGED_MODE) return {};
    Vector<std::string> answer;
    {
        ComPtr<IFileDialog> d;
        CoCreateInstance(dialog.ask == Ask::save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&d.p));
        if (d.p) {
            Vector<std::wstring> texts;
            texts.reserve(dialog.filters.size() * 2);
            Vector<COMDLG_FILTERSPEC> specs;
            for (const FileFilter &f : dialog.filters) {
                texts.push_back(wide(f.name));
                texts.push_back(wide(f.patterns));
                specs.push_back({texts[texts.size() - 2].c_str(), texts[texts.size() - 1].c_str()});
            }
            if (!specs.empty() && dialog.ask != Ask::folder) d->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
            if (!dialog.title.empty()) d->SetTitle(wide(dialog.title).c_str());
            if (!dialog.file_name.empty()) d->SetFileName(wide(dialog.file_name).c_str());
            if (!dialog.extension.empty()) d->SetDefaultExtension(wide(dialog.extension).c_str());
            if (!dialog.folder.empty()) {
                std::wstring folder = wide(dialog.folder);
                std::replace(folder.begin(), folder.end(), L'/', L'\\');    // (the shell knows only these)
                ComPtr<IShellItem> at;
                if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&at.p)))) d->SetFolder(at.p);
            }
            FILEOPENDIALOGOPTIONS options = 0;
            d->GetOptions(&options);
            options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
            if (dialog.ask == Ask::folder) options |= FOS_PICKFOLDERS;
            if (dialog.ask == Ask::open_several) options |= FOS_ALLOWMULTISELECT;
            d->SetOptions(options);
            Win *w = find(dialog.window);
            const auto add = [&answer](IShellItem *item) {
                PWSTR path = nullptr;
                if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return;
                answer.push_back(utf8(path));
                CoTaskMemFree(path);
            };
            if (FAILED(d->Show(w ? w->hwnd : nullptr))) {
                // (The user gave up.)
            } else if (dialog.ask == Ask::open_several) {
                ComPtr<IFileOpenDialog> open;
                ComPtr<IShellItemArray> items;
                DWORD count = 0;
                if (SUCCEEDED(d->QueryInterface(IID_PPV_ARGS(&open.p))) && SUCCEEDED(open->GetResults(&items.p)))
                    items->GetCount(&count);
                for (DWORD i = 0; i < count; ++i)
                    if (ComPtr<IShellItem> item; SUCCEEDED(items->GetItemAt(i, &item.p))) add(item.p);
            } else if (ComPtr<IShellItem> item; SUCCEEDED(d->GetResult(&item.p))) {
                add(item.p);
            }
        }
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return answer;
}

// ---- fonts ----

Vector<std::uint8_t> read_font(const wchar_t *name) {
    wchar_t folder[MAX_PATH];
    UINT n = GetWindowsDirectoryW(folder, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    std::wstring path = std::wstring(folder, n) + L"\\Fonts\\" + name;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    Vector<std::uint8_t> out;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < (LONGLONG{1} << 30)) {
        out.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD got = 0;
        if (!ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) || got != out.size()) out.clear();
    }
    CloseHandle(f);
    return out;
}

}  // namespace

std::unique_ptr<WindowSystem> make_window_system() {
    auto system = std::make_unique<Win32>();
    if (!system->usable()) return nullptr;
    return system;
}

Vector<SystemFont> system_ui_fonts() {
    struct Name {
        const wchar_t *file;
        int face;
    };
    // (Yu Gothic UI is the second face of its files, after Yu Gothic.)
    constexpr Name japanese[] = {{L"YuGothM.ttc", 1}, {L"meiryo.ttc", 2}, {L"msgothic.ttc", 1}};
    constexpr Name chinese[] = {{L"msyh.ttc", 1}, {L"msjh.ttc", 1}};
    constexpr Name korean[] = {{L"malgun.ttf", 0}};
    constexpr Name symbols[] = {{L"seguisym.ttf", 0}};
    Vector<SystemFont> out;
    auto first_of = [&out](std::span<const Name> names) {
        for (const Name &n : names) {
            Vector<std::uint8_t> file = read_font(n.file);
            if (file.empty()) continue;
            out.push_back({std::move(file), n.face});
            return;
        }
    };
    constexpr Name latin[] = {{L"segoeui.ttf", 0}, {L"tahoma.ttf", 0}, {L"arial.ttf", 0}};
    first_of(latin);
    // Han characters look as the user's language writes them.
    WORD language = PRIMARYLANGID(GetUserDefaultUILanguage());
    if (language == LANG_CHINESE) first_of(chinese);
    if (language == LANG_KOREAN) first_of(korean);
    first_of(japanese);
    if (language != LANG_CHINESE) first_of(chinese);
    if (language != LANG_KOREAN) first_of(korean);
    first_of(symbols);
    return out;
}

GlyphSource *system_glyphs() { return nullptr; }
std::optional<SystemFont> system_styled_font(bool bold, bool italic) {
    const wchar_t *segoe = bold ? italic ? L"segoeuiz.ttf" : L"segoeuib.ttf" : L"segoeuii.ttf";
    const wchar_t *arial = bold ? italic ? L"arialbi.ttf" : L"arialbd.ttf" : L"ariali.ttf";
    for (const wchar_t *name : {segoe, arial}) {
        Vector<std::uint8_t> file = read_font(name);
        if (!file.empty()) return SystemFont{std::move(file), 0};
    }
    return std::nullopt;
}
std::optional<SystemFont> system_monospace_font() {
    for (const wchar_t *name : {L"consola.ttf", L"cour.ttf"}) {
        Vector<std::uint8_t> file = read_font(name);
        if (!file.empty()) return SystemFont{std::move(file), 0};
    }
    return std::nullopt;
}

}  // namespace finlet
