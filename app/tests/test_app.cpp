#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <vector>

#include "check.hpp"
#include "desktop.hpp"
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

HWND handle(App &app, WindowId w) { return static_cast<HWND>(app.system()->native(w).window); }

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
    own_desktop();
    App app;
    Log log;
    WindowDesc main;
    main.title = "Finlet test";
    main.rect = {0, 0, 200, 100};
    CHECK(app.open(main, RendererKind::direct3d11, &log));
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
    CHECK_EQ(middle(app, 0), 0xff0000);
    CHECK_EQ(middle(app, a), 0x00ff00);
    CHECK_EQ(middle(app, b), 0x0000ff);
    CHECK(log.frames >= 3);

    // The program may keep a window that the user closes.
    log.keep = true;
    PostMessageW(handle(app, a), WM_CLOSE, 0, 0);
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
    PostMessageW(handle(app, 0), WM_CLOSE, 0, 0);
    bool on = true;
    for (int i = 0; i < 5 && on; ++i) on = app.step(0.1);
    CHECK(!on);
    CHECK(!app.is_open());
    CHECK(!app.step(0));
}
