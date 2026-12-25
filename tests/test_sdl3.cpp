/*
 * The SDL3 backend, on SDL's offscreen video driver and software renderer: no
 * display is needed. Input is tested by feeding made-up SDL events to
 * Platform::translate; drawing by reading the window's pixels back.
 */
#include <cstdint>
#include <cstdio>

#include "check.hpp"
#include "finlet/draw.hpp"
#include "finlet/sdl3.hpp"

using namespace finlet;

namespace {

/* SDL with a hidden 16 x 16 window, for one test. */
struct Fixture {
    SDL_Window *window = nullptr;
    bool ok = false;

    /* Offscreen and software by default; `native` uses SDL's own choice (a real
       display and a GPU renderer), which may not be there. */
    explicit Fixture(bool native = false) {
        if (native) {
            SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
            SDL_ResetHint(SDL_HINT_RENDER_DRIVER);
        } else {
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
            SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        }
        ok = SDL_Init(SDL_INIT_VIDEO);
        if (ok) window = SDL_CreateWindow("finlet", 16, 16, SDL_WINDOW_HIDDEN);
        ok = ok && window;
        if (!ok && !native) std::printf("  (SDL: %s)\n", SDL_GetError());
    }
    ~Fixture() {
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
    }
    SDL_WindowID id() const { return SDL_GetWindowID(window); }
};

Vector<Event> one(sdl3::Platform &p, const SDL_Event &e) {
    Vector<Event> out;
    p.translate(e, out);
    return out;
}

/* The pixel at x, y of a window's renderer, as 0xRRGGBBAA. */
std::uint32_t pixel(SDL_Renderer *r, int x, int y) {
    SDL_Rect rect{x, y, 1, 1};
    SDL_Surface *s = SDL_RenderReadPixels(r, &rect);
    if (!s) return 0xDEADBEEF;
    Uint8 cr = 0, cg = 0, cb = 0, ca = 0;
    SDL_ReadSurfacePixel(s, 0, 0, &cr, &cg, &cb, &ca);
    SDL_DestroySurface(s);
    return static_cast<std::uint32_t>(cr) << 24 | static_cast<std::uint32_t>(cg) << 16 |
           static_cast<std::uint32_t>(cb) << 8 | ca;
}

bool near_rgb(std::uint32_t a, std::uint32_t b, int tolerance = 2) {
    for (int shift = 8; shift < 32; shift += 8) {
        int ca = static_cast<int>((a >> shift) & 0xff), cb = static_cast<int>((b >> shift) & 0xff);
        if (ca - cb > tolerance || cb - ca > tolerance) return false;
    }
    return true;
}

}  // namespace

TEST(sdl3_scancodes) {
    CHECK(sdl3::key_from_scancode(SDL_SCANCODE_A) == Key::a);
    CHECK(sdl3::key_from_scancode(SDL_SCANCODE_0) == Key::digit0);
    CHECK(sdl3::key_from_scancode(SDL_SCANCODE_1) == Key::digit1);
    CHECK(sdl3::key_from_scancode(SDL_SCANCODE_KP_0) == Key::kp_0);
    CHECK(sdl3::key_from_scancode(SDL_SCANCODE_RGUI) == Key::right_super);
    CHECK(sdl3::key_from_scancode(SDL_SCANCODE_INTERNATIONAL3) == Key::international3);
    CHECK(sdl3::key_from_scancode(SDL_SCANCODE_MUTE) == Key::unknown);
}

TEST(sdl3_files) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    SDL_Event e;
    SDL_zero(e);
    e.drop.windowID = f.id();
    const auto send = [&](Uint32 type, const char *data = nullptr) {
        e.type = type;
        e.drop.data = data;
        return one(p, e);
    };
    CHECK(send(SDL_EVENT_DROP_BEGIN).empty());
    e.drop.x = 12.0f;
    auto out = send(SDL_EVENT_DROP_POSITION);
    CHECK(out.size() == 1 && out[0].type == EventType::files_over && out[0].pos.x == 12.0f);
    CHECK(send(SDL_EVENT_DROP_FILE, "/a").empty() && send(SDL_EVENT_DROP_FILE, "/b").empty());
    out = send(SDL_EVENT_DROP_COMPLETE);
    CHECK(out.size() == 1 && out[0].type == EventType::files_drop && out[0].text == "/a\n/b");
    send(SDL_EVENT_DROP_BEGIN);
    out = send(SDL_EVENT_DROP_COMPLETE);
    CHECK(out.size() == 1 && out[0].type == EventType::files_leave);
}

TEST(sdl3_keys) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = f.id();
    e.key.scancode = SDL_SCANCODE_C;
    e.key.mod = SDL_KMOD_LCTRL;
    e.key.down = true;
    e.key.timestamp = 2'500'000'000;
    auto out = one(p, e);
    CHECK_EQ(out.size(), 1);
    if (out.size() != 1) return;
    CHECK(out[0].type == EventType::key_down);
    CHECK(out[0].key == Key::c);
    CHECK_EQ(out[0].codepoint, U'c');
    CHECK((out[0].mods & mod_ctrl) != 0);
#if !defined(SDL_PLATFORM_APPLE)
    CHECK((out[0].mods & mod_primary) != 0);
#endif
    CHECK_NEAR(out[0].time, 2.5, 1e-9);

    e.key.scancode = SDL_SCANCODE_RETURN;   // a control character: no codepoint
    out = one(p, e);
    CHECK(out.size() == 1 && out[0].key == Key::enter && out[0].codepoint == 0);

    e.key.windowID = f.id() + 1000;   // not ours
    CHECK(one(p, e).empty());
}

TEST(sdl3_mouse) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = f.id();
    e.button.button = SDL_BUTTON_RIGHT;
    e.button.down = true;
    e.button.x = 3;
    e.button.y = 4;
    auto out = one(p, e);
    CHECK(out.size() == 1 && out[0].type == EventType::pointer_down && out[0].button == PointerButton::right);
    CHECK(out.size() == 1 && out[0].pos.x == 3 && out[0].pos.y == 4 && out[0].pointer == 0);
    CHECK(out.size() == 1 && out[0].kind == PointerKind::mouse);

    e.button.which = SDL_TOUCH_MOUSEID;   // made up from a touch: dropped
    CHECK(one(p, e).empty());

    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.windowID = f.id();
    e.wheel.y = 1;
    e.wheel.x = 0.5f;
    e.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    e.wheel.mouse_x = 7;
    out = one(p, e);
    CHECK(out.size() == 1 && out[0].type == EventType::wheel);
    CHECK(out.size() == 1 && out[0].delta.y == -1 && out[0].delta.x == -0.5f && out[0].precise);
    CHECK(out.size() == 1 && out[0].pos.x == 7);
}

TEST(sdl3_touch) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_FINGER_DOWN;
    e.tfinger.windowID = f.id();
    e.tfinger.touchID = 5;
    e.tfinger.fingerID = 0;
    e.tfinger.x = 0.5f;
    e.tfinger.y = 0.25f;
    e.tfinger.pressure = 0.75f;
    auto down = one(p, e);
    CHECK(down.size() == 1 && down[0].type == EventType::pointer_down && down[0].kind == PointerKind::touch);
    if (down.size() != 1) return;
    CHECK(down[0].pointer != 0);   // never the mouse's id, even for finger 0
    CHECK_NEAR(down[0].pos.x, 8, 1e-4);
    CHECK_NEAR(down[0].pos.y, 4, 1e-4);
    CHECK_NEAR(down[0].pressure, 0.75, 1e-6);

    e.type = SDL_EVENT_FINGER_MOTION;
    auto move = one(p, e);
    CHECK(move.size() == 1 && move[0].pointer == down[0].pointer);
    e.type = SDL_EVENT_FINGER_CANCELED;
    auto cancel = one(p, e);
    CHECK(cancel.size() == 1 && cancel[0].type == EventType::pointer_cancel && cancel[0].pointer == down[0].pointer);

    e.type = SDL_EVENT_FINGER_DOWN;   // the same finger again: a new pointer
    auto again = one(p, e);
    CHECK(again.size() == 1 && again[0].pointer != down[0].pointer);

    e.tfinger.touchID = SDL_MOUSE_TOUCHID;   // made up from the mouse: dropped
    CHECK(one(p, e).empty());
}

TEST(sdl3_pen_leaves) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_PEN_PROXIMITY_OUT;
    e.pproximity.windowID = f.id();
    e.pproximity.which = 7;
    CHECK(one(p, e).empty());   // it never did anything here

    SDL_Event m;
    SDL_zero(m);
    m.type = SDL_EVENT_PEN_MOTION;
    m.pmotion.windowID = f.id();
    m.pmotion.which = 7;
    auto move = one(p, m);
    CHECK(move.size() == 1 && move[0].kind == PointerKind::pen && move[0].pressure == 0.0f);
    auto leave = one(p, e);
    CHECK(leave.size() == 1 && leave[0].type == EventType::pointer_leave && leave[0].kind == PointerKind::pen);
    CHECK(move.size() == 1 && leave.size() == 1 && leave[0].pointer == move[0].pointer);
}

TEST(sdl3_pointer_modifiers) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    SDL_SetModState(SDL_KMOD_LSHIFT);
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = f.id();
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = true;
    auto out = one(p, e);
    CHECK(out.size() == 1 && out[0].mods == mod_shift);
    SDL_SetModState(SDL_KMOD_NONE);
}

/* A display of scale 2 whose window coordinates are framebuffer pixels (Windows, X11). */
TEST(sdl3_scaled_coordinates) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window, {2.0f});
    CHECK_NEAR(p.window_scale(0), 2, 0);
    CHECK_NEAR(p.window_size(0).x, 8, 0);   // 16 x 16 framebuffer pixels

    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = f.id();
    e.motion.x = 6;
    e.motion.y = 3;
    auto out = one(p, e);
    CHECK(out.size() == 1 && out[0].pos.x == 3 && out[0].pos.y == 1.5f);

    SDL_zero(e);
    e.type = SDL_EVENT_FINGER_DOWN;
    e.tfinger.windowID = f.id();
    e.tfinger.touchID = 5;
    e.tfinger.x = 0.5f;
    out = one(p, e);
    CHECK(out.size() == 1 && out[0].pos.x == 4);

    SDL_zero(e);
    e.type = SDL_EVENT_WINDOW_RESIZED;
    e.window.windowID = f.id();
    e.window.data1 = 30;
    e.window.data2 = 20;
    out = one(p, e);
    CHECK(out.size() == 1 && out[0].size.x == 15 && out[0].size.y == 10);

    WindowDesc tool;
    tool.rect = {0, 0, 40, 30};
    WindowId a = p.create_window(tool);
    int w = 0, h = 0;
    SDL_GetWindowSize(p.window(a), &w, &h);
    CHECK_EQ(w, 80);
    CHECK_EQ(h, 60);
    p.set_window_rect(a, {0, 0, 25, 20});
    SDL_SyncWindow(p.window(a));
    CHECK_NEAR(p.window_size(a).x, 25, 0);
    basic::Vec2 at{3, 4};
    CHECK(p.map_point(a, a, at) && at.x == 3 && at.y == 4);
    CHECK(!p.map_point(0, 99, at));
    if (p.capabilities().position_windows) {
        // (The offscreen driver leaves windows where they are: what counts is where SDL says.)
        int ax = 0, ay = 0, x0 = 0, y0 = 0;
        SDL_SetWindowPosition(p.window(a), 100, 120);
        SDL_SyncWindow(p.window(a));
        SDL_GetWindowPosition(p.window(a), &ax, &ay);
        SDL_GetWindowPosition(p.window(0), &x0, &y0);
        CHECK(p.map_point(a, 0, at));
        CHECK_NEAR(at.x, (ax - x0) / 2.0f + 3, 0.5f);
        CHECK_NEAR(at.y, (ay - y0) / 2.0f + 4, 0.5f);
    }
}

TEST(sdl3_text_and_windows) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_TEXT_EDITING;
    e.edit.windowID = f.id();
    e.edit.text = "\xE3\x81\x8B";   // か
    e.edit.start = 1;
    e.edit.length = -1;
    auto out = one(p, e);
    CHECK(out.size() == 1 && out[0].type == EventType::composition && out[0].text == "\xE3\x81\x8B");
    CHECK(out.size() == 1 && out[0].cursor == 1 && out[0].selection_length == 0);

    SDL_zero(e);
    e.type = SDL_EVENT_WINDOW_RESIZED;
    e.window.windowID = f.id();
    e.window.data1 = 30;
    e.window.data2 = 20;
    out = one(p, e);
    CHECK(out.size() == 1 && out[0].type == EventType::window_resize && out[0].size.x == 30 && out[0].size.y == 20);
    e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    out = one(p, e);
    CHECK(out.size() == 1 && out[0].type == EventType::window_close && out[0].window == 0);

    // wake() pushes an event that translates to nothing.
    p.wake();
    SDL_Event got;
    bool seen = false;
    while (SDL_PollEvent(&got)) {
        Vector<Event> none;
        p.translate(got, none);
        seen = seen || got.type >= SDL_EVENT_USER;
        CHECK(none.empty() || got.type < SDL_EVENT_USER);
    }
    CHECK(seen);
}

TEST(sdl3_clipboard) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    p.set_clipboard_text("finlet");
    p.request_clipboard_text(0);
    Vector<Event> out;
    p.take_pending(out);
    CHECK(out.size() == 1 && out[0].type == EventType::clipboard_text && out[0].text == "finlet");
    out.clear();
    p.take_pending(out);
    CHECK(out.empty());
}

TEST(sdl3_clipboard_pictures) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    CHECK(p.set_clipboard_image({"PNG file", "BMP file"}));
    CHECK(p.request_clipboard_image(0));
    Vector<Event> out;
    p.take_pending(out);
    CHECK(out.size() == 1 && out[0].type == EventType::clipboard_image && out[0].text == "PNG file");
}

TEST(sdl3_opens_links_only) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    CHECK(!p.open_url("C:\\Windows\\System32\\calc.exe") && !p.open_url("file:///C:/x") && !p.open_url("https://"));
}

TEST(sdl3_textures_are_uploaded_again_after_a_reset) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    sdl3::Renderer r(p);
    SDL_Renderer *before = r.renderer(0);
    CHECK(before != nullptr);
    if (!before) return;
    const std::uint8_t red[] = {255, 0, 0, 255};
    DrawList l;
    l.image(rect(0, 0, 20, 20), TextureId::finlet_texture(1));
    Frame frame;
    TextureRequest t;
    t.id = TextureId::finlet_texture(1);
    t.width = t.height = 1;
    t.pixels = red;
    t.row_bytes = 4;
    frame.textures.push_back(t);
    DrawData d;
    d.size = as<Vec2>(p.window_size(0));
    d.lists.push_back(&l);
    frame.windows.push_back(d);
    r.options().present = false;
    for (std::uint32_t what : {0u, static_cast<std::uint32_t>(SDL_EVENT_RENDER_DEVICE_RESET),
                               static_cast<std::uint32_t>(SDL_EVENT_RENDER_DEVICE_LOST)}) {
        SDL_Event e;
        SDL_zero(e);
        e.type = what;
        e.render.windowID = SDL_GetWindowID(f.window);
        Vector<Event> out;
        if (what) p.translate(e, out);
        CHECK(out.empty());
        r.render(frame);
        frame.textures.clear();
        const SDL_Rect at{5, 5, 1, 1};
        SDL_Surface *s = SDL_RenderReadPixels(r.renderer(0), &at);
        CHECK(s != nullptr);
        if (!s) continue;
        std::uint8_t c[4] = {};
        SDL_ReadSurfacePixel(s, 0, 0, &c[0], &c[1], &c[2], &c[3]);
        SDL_DestroySurface(s);
        CHECK(c[0] == 255 && c[1] == 0);
    }
}

TEST(sdl3_child_windows) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    sdl3::Platform p(f.window);
    CHECK(p.capabilities().windows);
    WindowDesc tool;
    tool.title = "tool";
    tool.rect = {10, 10, 40, 30};
    WindowId a = p.create_window(tool);
    CHECK(a != 0);
    CHECK_NEAR(p.window_size(a).x, 40, 0.5);
    // A child of it: a popup where the driver has them, else a window.
    WindowDesc child;
    child.popup = p.capabilities().popup_windows;
    child.parent = a;
    child.rect = {5, 5, 20, 10};
    WindowId b = p.create_window(child);
    CHECK(b != 0 && b != a);
    if (b == 0) return;
    CHECK(p.window(a) != nullptr && p.window(b) != nullptr);
    WindowId back = 99;
    CHECK(p.window_id(SDL_GetWindowID(p.window(b)), back) && back == b);
    p.destroy_window(a);   // closes the child with it
    CHECK(p.window(a) == nullptr && p.window(b) == nullptr);
    p.destroy_window(0);   // the program's: kept
    CHECK(p.window(0) == f.window);
}

namespace {

/* Draws a small scene and checks its pixels; on the window of `f`. */
void draw_and_check(Fixture &f) {
    sdl3::Platform p(f.window);
    sdl3::RendererOptions options;
    options.present = false;   // read the pixels back before presenting
    options.clear_color[0] = options.clear_color[1] = options.clear_color[2] = 1.0f;   // white
    sdl3::Renderer r(p, options);
    SDL_Renderer *sdl = r.renderer(0);
    CHECK(sdl != nullptr);
    if (!sdl) return;

    // A coverage texture: left column opaque, the rest clear.
    std::uint8_t cover[4] = {255, 0, 255, 0};   // 2 x 2
    TextureRequest create;
    create.kind = TextureRequest::Kind::create;
    create.id = TextureId::finlet_texture(1);
    create.format = TextureFormat::a8;
    create.width = 2;
    create.height = 2;
    create.pixels = cover;
    create.row_bytes = 2;

    DrawList dl;
    dl.fill_rect(rect(0, 0, 8, 16), rgba8(255, 0, 0));       // left half red
    dl.fill_rect(rect(8, 0, 8, 16), rgba8(0, 0, 255, 128));  // right half: blue at half over white
    dl.push_clip(rect(0, 0, 16, 4));
    dl.fill_rect(rect(0, 0, 16, 16), rgba8(0, 255, 0));      // green, clipped to the top 4 rows
    dl.pop_clip();
    dl.image(rect(0, 12, 16, 4), TextureId::finlet_texture(1), vec2(0, 0), vec2(1, 1),
             rgba8(0, 0, 0));                                 // black where covered: the left 8 columns

    Frame frame;
    frame.textures.push_back(create);
    DrawData d;
    d.window = 0;
    d.size = {16, 16};
    d.scale = 1;
    d.lists.push_back(&dl);
    frame.windows.push_back(d);
    r.render(frame);

    CHECK(near_rgb(pixel(sdl, 2, 2), 0x00FF00FF));    // clipped green on top
    CHECK(near_rgb(pixel(sdl, 2, 8), 0xFF0000FF));    // red
    CHECK(near_rgb(pixel(sdl, 12, 8), 0x7F7FFFFF));   // half blue over white
    CHECK(near_rgb(pixel(sdl, 2, 14), 0x000000FF));   // the texture's covered half, black
    CHECK(near_rgb(pixel(sdl, 13, 14), 0x7F7FFFFF));  // its clear half shows what was under

    // A later frame with no texture requests still has the texture.
    frame.textures.clear();
    r.render(frame);
    CHECK(near_rgb(pixel(sdl, 2, 14), 0x000000FF));
}

}  // namespace

TEST(sdl3_renderer_draws) {
    Fixture f;
    if (!f.ok) return CHECK(f.ok);
    draw_and_check(f);
}

/* The same on SDL's own choice of driver and renderer (premultiplied blending on
   a GPU), where there is a display; skipped where there is none. */
TEST(sdl3_renderer_draws_natively) {
    Fixture f(true);
    if (!f.ok) {
        std::printf("  (no display: skipped)\n");
        return;
    }
    SDL_Renderer *probe = SDL_CreateRenderer(f.window, nullptr);
    if (!probe) {
        std::printf("  (no renderer: skipped)\n");
        return;
    }
    std::printf("  (%s on %s)\n", SDL_GetRendererName(probe), SDL_GetCurrentVideoDriver());
    draw_and_check(f);   // adopts the window's renderer
    SDL_DestroyRenderer(probe);
}
