#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "desktop.hpp"
#else
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "xlib.hpp"
#endif

#include <vector>

#include "check.hpp"
#include "finlet/app.hpp"

using namespace finlet;

namespace {

struct Log : AppDelegate {
    std::vector<WindowId> asked, closed;
    bool keep = false;
    int frames = 0;
    bool close_requested(WindowId w) override {
        asked.push_back(w);
        return keep;
    }
    void window_closed(WindowId w) override { closed.push_back(w); }
    void frame(double) override { ++frames; }
};

/* The user closes a window. */
void user_closes(App &app, WindowId w) {
    const NativeWindow n = app.system()->native(w);
#if defined(_WIN32)
    PostMessageW(static_cast<HWND>(n.window), WM_CLOSE, 0, 0);
#else
    x11::Xlib x;
    x.load();
    auto *display = static_cast<x11::Display *>(n.display);
    x11::XEvent e;
    e.message.type = x11::client_message;
    e.message.window = static_cast<x11::Id>(reinterpret_cast<std::uintptr_t>(n.window));
    e.message.message_type = x.XInternAtom(display, "WM_PROTOCOLS", 0);
    e.message.format = 32;
    e.message.data[0] = static_cast<long>(x.XInternAtom(display, "WM_DELETE_WINDOW", 0));
    x.XSendEvent(display, e.message.window, 0, 0, &e);
    x.XSync(display, 0);
#endif
}

Control &root(App &app, WindowId window, Color c) {
    Control &r = app.ui().tree().create(LayoutKind::panel);
    r.set_anchor(Anchor::full());
    r.set_style(style::background, c);
    app.ui().router().add_root(r, window);
    return r;
}
/* The colour of the pixel in the middle of a window, 0xRRGGBB. */
int middle(App &app, WindowId window) {
    Vector<std::uint8_t> p;
    std::uint32_t w = 0, h = 0;
    if (!app.renderer()->capture(window, p, w, h)) return -1;
    std::size_t i = (std::size_t{h / 2} * w + w / 2) * 4;
    return p[i] << 16 | p[i + 1] << 8 | p[i + 2];
}

}  // namespace

TEST(app_many_windows) {
#if defined(_WIN32)
    own_desktop();
    constexpr RendererKind renderer = RendererKind::direct3d11;
#else
    if (!std::getenv("FINLET_TEST_ON_SCREEN")) {
        std::printf("  not tested without FINLET_TEST_ON_SCREEN: the windows show\n");
        return;
    }
    constexpr RendererKind renderer = RendererKind::automatic;
#endif
    App app;
    Log log;
    WindowDesc main;
    main.title = "Finlet test";
    main.rect = {0, 0, 200, 100};
    CHECK(app.open(main, renderer, &log));
    if (!app.is_open()) return;
    root(app, 0, rgba8(255, 0, 0));
    WindowDesc tool = main;
    tool.title = "Tool";
    tool.rect = {20, 20, 120, 80};
    WindowId a = app.open_window(tool);
    tool.parent = a;
    WindowId b = app.open_window(tool);
    CHECK(a != 0 && b != 0 && a != b);
    root(app, a, rgba8(0, 255, 0));
    root(app, b, rgba8(0, 0, 255));
    for (int i = 0; i < 3; ++i) CHECK(app.step(0));
    for (int i = 0; i < 100 && middle(app, b) != 0x0000ff; ++i) app.step(0.05);    // (X shows them when it can)
    CHECK_EQ(middle(app, 0), 0xff0000);
    CHECK_EQ(middle(app, a), 0x00ff00);
    CHECK_EQ(middle(app, b), 0x0000ff);
    CHECK(log.frames >= 3);
    // (Only the user closes a window of Wayland: here the program does.)
    if (app.system()->native(0).kind == NativeWindow::Kind::wayland) {
        app.close_window(a);
        CHECK(app.step(0));
        CHECK((log.closed == std::vector<WindowId>{b, a}));
        CHECK(app.step(0));
        CHECK_EQ(middle(app, 0), 0xff0000);
        app.close_window(0);
        CHECK(!app.step(0));
        return;
    }

    // The program may keep a window that the user closes.
    log.keep = true;
    user_closes(app, a);
    app.step(0.1);
    CHECK((log.asked == std::vector<WindowId>{a}));
    CHECK(log.closed.empty());
    // Closed, the one that belongs to it goes too.
    app.close_window(a);
    CHECK(app.step(0));
    CHECK((log.closed == std::vector<WindowId>{b, a}));
    CHECK(app.ui().router().roots(a).empty());
    CHECK(app.step(0));
    CHECK_EQ(middle(app, 0), 0xff0000);
    // The main window ends it.
    log.keep = false;
    user_closes(app, 0);
    bool on = true;
    for (int i = 0; i < 5 && on; ++i) on = app.step(0.1);
    CHECK(!on);
    CHECK(!app.is_open());
    CHECK(!app.step(0));
}
