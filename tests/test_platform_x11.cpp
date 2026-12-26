// X11's windows. A second connection plays the other programs and the user: what it sends goes
// only to these windows. They open outside the screens and never take the keyboard;
// FINLET_TEST_ON_SCREEN=1 tests ordinary windows too, which the user sees for a moment.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "finlet/window.hpp"
#include "xlib.hpp"

using namespace finlet;

namespace {

struct Fixture {
    static constexpr float away = -8000.0f;
    std::unique_ptr<WindowSystem> system;
    x11::Xlib x;
    x11::Display *other = nullptr;
    x11::Id window = 0, mine = 0;

    explicit Fixture(bool on_screen = false) {
        x11::clipboard_name = "FINLET_TEST_CLIPBOARD";
        setenv("FINLET_WINDOWS", "x11", 1);
        system = make_window_system();
        if (!system) {
            std::printf("  no X server here: not tested\n");
            CHECK(std::getenv("FINLET_NEED_RENDERERS") == nullptr);
            return;
        }
        if (on_screen && !std::getenv("FINLET_TEST_ON_SCREEN")) {
            std::printf("  not tested without FINLET_TEST_ON_SCREEN\n");
            return;
        }
        WindowDesc d{.title = "test", .rect = {away, away, 300, 200}};
        d.popup = !on_screen;
        if (on_screen) d.rect = {100, 100, 300, 200};
        CHECK(system->open(d));
        x.load();
        other = x.XOpenDisplay(nullptr);
        window = id(0);
        x11::WindowAttributes a;
        a.event_mask = x11::property_mask;
        mine = x.XCreateWindow(other, x.XRootWindow(other, x.XDefaultScreen(other)), 0, 0, 1, 1, 0, 0, 1, nullptr,
                               x11::with_event_mask, &a);
        until([this] { return system->window_shown(0); });
        events();
    }
    ~Fixture() {
        if (other) x.XCloseDisplay(other);
    }
    explicit operator bool() const { return other != nullptr; }

    x11::Id id(WindowId w) const {
        return static_cast<x11::Id>(reinterpret_cast<std::uintptr_t>(system->native(w).window));
    }
    x11::Id atom(const char *name) { return x.XInternAtom(other, name, 0); }
    float scale() const { return system->window_scale(0); }

    std::vector<Event> all;    // since the last `events`
    bool focused = false;
    void pump() {
        for (Event e; system->poll(e);) {
            if (e.window == 0 && e.type == EventType::window_focus) focused = true;
            if (e.window == 0 && e.type == EventType::window_blur) focused = false;
            all.push_back(e);
        }
    }
    std::vector<Event> events() {
        x.XSync(other, 0);
        system->wait(0.05);    // (it is a round trip away)
        pump();
        return std::exchange(all, {});
    }
    bool until(const std::function<bool()> &done, double seconds = 5.0) {
        for (double end = system->now() + seconds; system->now() < end;) {
            pump();
            if (done()) return true;
            system->wait(0.02);
        }
        return false;
    }
    std::vector<Event> send(x11::XEvent e, EventType type) {
        e.any.window = window;
        x.XSendEvent(other, window, 0, 0, &e);
        std::vector<Event> out = events();
        std::erase_if(out, [type](const Event &i) { return i.type != type; });
        return out;
    }
    std::vector<Event> pointer(int type, float at_x, float at_y, unsigned button, EventType wanted, unsigned state = 0) {
        x11::XEvent e;
        e.input.type = type;
        e.input.x = static_cast<int>(std::lround(at_x * scale()));
        e.input.y = static_cast<int>(std::lround(at_y * scale()));
        e.input.detail = button;
        e.input.state = state;
        return send(e, wanted);
    }
    std::vector<Event> crossing(int type, EventType wanted, int mode = 0) {
        x11::XEvent e;
        e.crossing.type = type;
        e.crossing.mode = mode;
        return send(e, wanted);
    }
    std::vector<Event> key(bool down, unsigned code, EventType wanted, unsigned state = 0) {
        x11::XEvent e;
        e.input.type = down ? x11::key_press : x11::key_release;
        e.input.detail = code + 8;
        e.input.state = state;
        return send(e, wanted);
    }
    basic::Vec2 between(WindowId from, WindowId to) {
        basic::Vec2 at{0, 0};
        CHECK(system->map_point(from, to, at));
        return at;
    }
    /* What another program is told: an event of a type at its window, or nothing. */
    bool told(int type, x11::XEvent &e) {
        return until([&] {
            while (x.XPending(other) > 0) {
                x.XNextEvent(other, &e);
                if (e.type == type) return true;
            }
            return false;
        });
    }
};

}  // namespace

TEST(a_window_has_the_size_asked_for) {
    Fixture f;
    if (!f) return;
    basic::Vec2 size = f.system->window_size(0);
    CHECK_NEAR(size.x, 300, 1);
    CHECK_NEAR(size.y, 200, 1);
    CHECK(f.system->window_shown(0));
    CHECK(f.system->native(0).kind == NativeWindow::Kind::x11 && f.system->native(0).display != nullptr);
    CHECK(f.system->native(7).window == nullptr);
    CHECK(!f.system->open({}));                       // there is one
    CHECK(make_window_system() == nullptr);           // and one system
    basic::Rect area = f.system->work_area(0);
    CHECK(area.w > 300 && area.h > 200 && area.x > 0);
    f.system->set_window_rect(0, {Fixture::away, Fixture::away, 400, 250});
    auto told = f.events();
    auto e = std::find_if(told.begin(), told.end(), [](const Event &i) { return i.type == EventType::window_resize; });
    CHECK(e != told.end());
    if (e != told.end()) CHECK_NEAR(e->size.x, 400, 1);
    CHECK_EQ(f.system->framebuffer_size(0).height, std::lround(250 * f.scale()));
}

TEST(the_mouse_gives_events) {
    Fixture f;
    if (!f) return;
    x11::XEvent move;
    move.input.type = x11::motion_notify;
    move.input.x = static_cast<int>(std::lround(20 * f.scale()));
    move.any.window = f.window;
    f.x.XSendEvent(f.other, f.window, 0, 0, &move);
    auto all = f.events();
    CHECK(all.size() == 2 && all[0].type == EventType::pointer_enter && all[1].type == EventType::pointer_move);
    if (all.size() == 2) CHECK_NEAR(all[1].pos.x, 20, 1);
    auto down = f.pointer(x11::button_press, 20, 30, 1, EventType::pointer_down, x11::shift_mask);
    CHECK(down.size() == 1 && down[0].button == PointerButton::left && down[0].pressure == 1.0f && down[0].mods == mod_shift);
    // It leaves the window with the button held: that is told when it is let go.
    CHECK_EQ(f.crossing(x11::leave_notify, EventType::pointer_leave).size(), 0);
    auto away = f.pointer(x11::motion_notify, -40, -10, 0, EventType::pointer_move);
    CHECK(away.size() == 1 && away[0].pos.x < 0);
    x11::XEvent up;
    up.input.type = x11::button_release;
    up.input.detail = 1;
    up.any.window = f.window;
    f.x.XSendEvent(f.other, f.window, 0, 0, &up);
    all = f.events();
    CHECK(all.size() == 2 && all[0].type == EventType::pointer_up && all[1].type == EventType::pointer_leave);
    CHECK_EQ(f.pointer(x11::button_release, 0, 0, 1, EventType::pointer_up).size(), 0);    // its press was not ours
    CHECK_EQ(f.crossing(x11::enter_notify, EventType::pointer_enter).size(), 0);           // (it is inside since)
    CHECK_EQ(f.crossing(x11::leave_notify, EventType::pointer_leave, 1).size(), 0);        // another program's grab
    CHECK_EQ(f.crossing(x11::leave_notify, EventType::pointer_leave).size(), 1);
    CHECK_EQ(f.crossing(x11::enter_notify, EventType::pointer_enter).size(), 1);
    auto x2 = f.pointer(x11::button_press, 5, 5, 9, EventType::pointer_down);
    CHECK(x2.size() == 1 && x2[0].button == PointerButton::x2);
    auto right = f.pointer(x11::button_press, 5, 5, 3, EventType::pointer_down);
    CHECK(right.size() == 1 && right[0].button == PointerButton::right);
}

TEST(the_wheel_scrolls_up_and_right_for_positive_turns) {
    Fixture f;
    if (!f) return;
    auto up = f.pointer(x11::button_press, 5, 5, 4, EventType::wheel);
    CHECK(up.size() == 1 && up[0].delta.y == 1.0f && up[0].delta.x == 0 && !up[0].precise);
    CHECK_EQ(f.pointer(x11::button_release, 5, 5, 4, EventType::wheel).size(), 0);
    auto side = f.pointer(x11::button_press, 5, 5, 7, EventType::wheel);
    CHECK(side.size() == 1 && side[0].delta.x == 1.0f);
}

TEST(keys_are_places_on_the_keyboard) {
    Fixture f;
    if (!f) return;
    auto a = f.key(true, 30, EventType::key_down);
    CHECK(a.size() == 1 && a[0].key == Key::a && !a[0].repeat && a[0].codepoint == U'a');
    a = f.key(true, 30, EventType::key_down, x11::control_mask);
    CHECK(a.size() == 1 && a[0].repeat && a[0].mods == (mod_ctrl | mod_primary));
    a = f.key(false, 30, EventType::key_up);
    CHECK(a.size() == 1 && a[0].key == Key::a && !a[0].repeat);
    struct {
        unsigned code;
        Key key;
    } keys[] = {{105, Key::left}, {75, Key::kp_4}, {28, Key::enter}, {96, Key::kp_enter}, {97, Key::right_ctrl},
                {111, Key::delete_}, {88, Key::f12}, {183, Key::f13}, {15, Key::tab}, {69, Key::num_lock},
                {119, Key::pause}, {125, Key::left_super}, {92, Key::international4}, {102, Key::home}, {240, Key::unknown}};
    for (auto &k : keys) {
        auto e = f.key(true, k.code, EventType::key_down);
        CHECK(e.size() == 1 && e[0].key == k.key);
    }
    // A modifier counts with its own press, and not with its release.
    auto shift = f.key(true, 42, EventType::key_down);
    CHECK(shift.size() == 1 && shift[0].mods == mod_shift);
    shift = f.key(false, 42, EventType::key_up, x11::shift_mask);
    CHECK(shift.size() == 1 && shift[0].mods == mod_none);
}

TEST(text_comes_while_a_field_asks_for_it) {
    Fixture f;
    if (!f) return;
    CHECK_EQ(f.key(true, 30, EventType::text).size(), 0);
    f.key(false, 30, EventType::text);
    for (TextInputKind kind : {TextInputKind::text, TextInputKind::password}) {    // with and without an input method
        f.system->start_text_input(0, kind, {10, 10, 1, 20});
        auto t = f.key(true, 30, EventType::text);
        CHECK(t.size() == 1 && t[0].text == "a");
        f.key(false, 30, EventType::text);
        t = f.key(true, 30, EventType::text, x11::shift_mask);
        CHECK(t.size() == 1 && t[0].text == "A");
        CHECK_EQ(f.key(true, 28, EventType::text).size(), 0);                      // enter
        CHECK_EQ(f.key(true, 14, EventType::text).size(), 0);                      // backspace
        CHECK_EQ(f.key(true, 2, EventType::text, x11::control_mask).size(), 0);    // Ctrl+1
    }
    f.system->stop_text_input(0);
    CHECK_EQ(f.key(true, 48, EventType::text).size(), 0);
}

TEST(popups_and_windows_of_a_window) {
    Fixture f;
    if (!f) return;
    CHECK_EQ(f.system->create_window({.rect = {0, 0, 50, 50}, .parent = 99, .popup = true}), 0);
    WindowId menu = f.system->create_window({.rect = {5, 6, 70, 90}, .parent = 0, .popup = true});
    WindowId sub = f.system->create_window({.rect = {7, 8, 30, 20}, .parent = menu, .popup = true});
    CHECK(menu != 0 && sub != 0 && menu != sub);
    CHECK_NEAR(f.system->window_size(menu).x, 70, 1);
    CHECK_NEAR(f.between(menu, 0).x, 5, 1);
    CHECK_NEAR(f.between(menu, 0).y, 6, 1);
    CHECK_NEAR(f.between(sub, 0).y, 14, 1);
    f.events();
    f.system->set_window_rect(0, {Fixture::away + 40, Fixture::away + 25, 300, 200});    // its menus go with it
    f.events();
    f.events();
    CHECK_NEAR(f.between(menu, 0).x, 5, 1);
    CHECK_NEAR(f.between(sub, menu).y, 8, 1);
    basic::Vec2 at{};
    CHECK(!f.system->map_point(0, 99, at) && !f.system->map_point(99, 0, at));
    f.system->destroy_window(menu);
    CHECK(f.system->native(menu).window == nullptr && f.system->native(sub).window == nullptr);
    for (const Event &e : f.events()) CHECK_EQ(e.window, 0);
    f.system->destroy_window(0);                      // the main one stays
    CHECK(f.system->native(0).window != nullptr);
    f.system->set_cursor(0, Cursor::text);
    f.system->set_cursor(0, Cursor::hidden);
    f.system->set_cursor(0, Cursor::arrow);
    f.system->set_window_title(0, "\u30BF\u30A4\u30C8\u30EB");
    f.events();
}

TEST(the_clipboard_goes_both_ways) {
    Fixture f;
    if (!f) return;
    const x11::Id board = f.atom("FINLET_TEST_CLIPBOARD"), utf8 = f.atom("UTF8_STRING"), into = f.atom("INTO");
    std::string got;
    auto ask = [&] {
        got = "?";
        f.system->request_clipboard_text(0);
        f.until([&] {
            for (const Event &e : f.all)
                if (e.type == EventType::clipboard_text) {
                    got = e.text;
                    return true;
                }
            return false;
        });
        f.all.clear();
    };
    ask();                                            // nobody has any
    CHECK(got.empty());
    f.system->set_clipboard_text("\u6587\u5B57");
    ask();
    CHECK(got == "\u6587\u5B57");

    // Another program asks for it.
    auto text_of = [&](x11::Id property) {
        x11::Id type = 0;
        int format = 0;
        unsigned long n = 0, after = 0;
        unsigned char *data = nullptr;
        f.x.XGetWindowProperty(f.other, f.mine, property, 0, 1 << 20, 1, 0, &type, &format, &n, &after, &data);
        std::string s(reinterpret_cast<char *>(data), data ? n : 0);
        if (data) f.x.XFree(data);
        return s;
    };
    x11::XEvent e;
    f.x.XConvertSelection(f.other, board, utf8, into, f.mine, 0);
    f.x.XFlush(f.other);
    CHECK(f.told(x11::selection_notify, e) && e.selection.property == into);
    CHECK(text_of(into) == "\u6587\u5B57");
    f.x.XConvertSelection(f.other, board, f.atom("image/png"), into, f.mine, 0);
    f.x.XFlush(f.other);
    CHECK(f.told(x11::selection_notify, e) && e.selection.property == 0);

    // And has text: at once, then in parts. Then it goes away in the middle, and another has some.
    f.x.XSetSelectionOwner(f.other, board, f.mine, 0);
    f.x.XSync(f.other, 0);
    for (int turn = 0; turn < 4; ++turn) {
        const bool parts = turn == 1 || turn == 2, goes = turn == 2;
        got = "?";
        f.system->request_clipboard_text(0);
        CHECK(f.told(x11::selection_request, e));
        const x11::SelectionRequestEvent r = e.request;
        auto put = [&](x11::Id type, const char *text, int size) {
            f.x.XChangeProperty(f.other, r.requestor, r.property, type, type == utf8 ? 8 : 32, 0,
                                reinterpret_cast<const unsigned char *>(text), size);
        };
        const long bytes = 4;
        if (parts) {
            f.x.XSelectInput(f.other, r.requestor, x11::property_mask);
            put(f.atom("INCR"), reinterpret_cast<const char *>(&bytes), 1);
        } else {
            put(utf8, "a\r\nb", 4);
        }
        x11::XEvent answer;
        answer.selection.type = x11::selection_notify;
        answer.selection.window = r.requestor;
        answer.selection.selection = r.selection;
        answer.selection.target = r.target;
        answer.selection.property = r.property;
        f.x.XSendEvent(f.other, r.requestor, 0, 0, &answer);
        f.x.XFlush(f.other);
        if (goes) {
            do CHECK(f.told(x11::property_notify, e));
            while (e.type == x11::property_notify && e.property.state == 0);
            const double start = f.system->now();
            while (f.system->now() - start < 2.1) f.system->wait(0.1);
            continue;
        }
        if (parts)
            for (const char *part : {"ab", "cd", ""}) {
                do CHECK(f.told(x11::property_notify, e));    // it took the one before
                while (e.type == x11::property_notify && e.property.state == 0);
                put(utf8, part, static_cast<int>(std::string_view(part).size()));
                f.x.XFlush(f.other);
            }
        f.until([&] {
            for (const Event &i : f.all)
                if (i.type == EventType::clipboard_text) {
                    got = i.text;
                    return true;
                }
            return false;
        });
        f.all.clear();
        CHECK(got == (parts ? "abcd" : "a\nb"));
    }
}

TEST(the_clipboard_takes_pictures) {
    Fixture f;
    if (!f) return;
    const x11::Id board = f.atom("FINLET_TEST_CLIPBOARD"), png = f.atom("image/png"), into = f.atom("INTO");
    std::string got;
    const auto answered = [&](EventType type) {
        return f.until([&] {
            for (const Event &e : f.all)
                if (e.type == type) {
                    got = e.text;
                    f.all.clear();
                    return true;
                }
            return false;
        });
    };
    f.system->set_clipboard_text("text");
    CHECK(f.system->request_clipboard_image(0) && answered(EventType::clipboard_image) && got.empty());
    CHECK(f.system->set_clipboard_image({"PNG file", "BMP file"}));
    CHECK(f.system->request_clipboard_image(0) && answered(EventType::clipboard_image) && got == "PNG file");
    f.system->request_clipboard_text(0);
    CHECK(answered(EventType::clipboard_text) && got.empty());

    // Another program asks for it, and for a text.
    x11::XEvent e;
    f.x.XConvertSelection(f.other, board, png, into, f.mine, 0);
    f.x.XFlush(f.other);
    CHECK(f.told(x11::selection_notify, e) && e.selection.property == into);
    f.x.XConvertSelection(f.other, board, f.atom("UTF8_STRING"), into, f.mine, 0);
    f.x.XFlush(f.other);
    CHECK(f.told(x11::selection_notify, e) && e.selection.property == 0);

    // And has one: none, at once, in parts.
    f.x.XSetSelectionOwner(f.other, board, f.mine, 0);
    f.x.XSync(f.other, 0);
    for (int turn = 0; turn < 3; ++turn) {
        CHECK(f.system->request_clipboard_image(0));
        CHECK(f.told(x11::selection_request, e) && e.request.target == png);
        const x11::SelectionRequestEvent r = e.request;
        const auto put = [&](x11::Id type, int format, const void *data, int size) {
            f.x.XChangeProperty(f.other, r.requestor, r.property, type, format, 0, static_cast<const unsigned char *>(data), size);
        };
        const long size = 4;
        if (turn == 1) put(png, 8, "a\0b", 3);
        if (turn == 2) {
            f.x.XSelectInput(f.other, r.requestor, x11::property_mask);
            put(f.atom("INCR"), 32, &size, 1);
        }
        x11::XEvent answer;
        answer.selection.type = x11::selection_notify;
        answer.selection.window = r.requestor;
        answer.selection.selection = r.selection;
        answer.selection.target = r.target;
        answer.selection.property = turn == 0 ? 0 : r.property;
        f.x.XSendEvent(f.other, r.requestor, 0, 0, &answer);
        f.x.XFlush(f.other);
        if (turn == 2)
            for (const char *part : {"ab", "cd", ""}) {
                do CHECK(f.told(x11::property_notify, e));    // it took the one before
                while (e.type == x11::property_notify && e.property.state == 0);
                put(png, 8, part, static_cast<int>(std::string_view(part).size()));
                f.x.XFlush(f.other);
            }
        CHECK(answered(EventType::clipboard_image));
        CHECK(got == (turn == 0 ? std::string() : turn == 1 ? std::string("a\0b", 3) : "abcd"));
    }
}

TEST(files_are_dropped_on_a_window) {
    Fixture f;
    if (!f) return;
    const x11::Id list = f.atom("text/uri-list"), selection = f.atom("XdndSelection");
    const auto send = [&](const char *what, long a, long b, long c) {
        x11::XEvent e;
        e.message.type = x11::client_message;
        e.message.window = f.window;
        e.message.message_type = f.atom(what);
        e.message.format = 32;
        e.message.data[0] = static_cast<long>(f.mine);
        e.message.data[1] = a;
        e.message.data[2] = b;
        e.message.data[3] = c;
        f.x.XSendEvent(f.other, f.window, 0, 0, &e);
        f.x.XFlush(f.other);
    };
    int rx = 0, ry = 0;
    x11::Id child = 0;
    f.x.XTranslateCoordinates(f.other, f.window, f.x.XRootWindow(f.other, f.x.XDefaultScreen(f.other)), 0, 0, &rx, &ry, &child);
    // (The protocol has 16 bits for each; the window is outside the screens.)
    const long place = static_cast<long>(static_cast<std::uint32_t>(rx & 0xFFFF) << 16 | static_cast<std::uint32_t>(ry & 0xFFFF));
    x11::XEvent e;

    send("XdndEnter", 5L << 24, static_cast<long>(f.atom("text/plain")), 0);    // no files
    send("XdndPosition", 0, place, 0);
    CHECK(f.told(x11::client_message, e) && e.message.message_type == f.atom("XdndStatus") && (e.message.data[1] & 1) == 0);
    send("XdndLeave", 0, 0, 0);
    CHECK(f.events().empty());

    send("XdndEnter", 5L << 24, static_cast<long>(f.atom("text/plain")), static_cast<long>(list));
    send("XdndPosition", 0, place, 0);
    CHECK(f.told(x11::client_message, e) && (e.message.data[1] & 1) == 1 &&
          e.message.data[4] == static_cast<long>(f.atom("XdndActionCopy")));
    auto all = f.events();
    CHECK(all.size() == 1 && all[0].type == EventType::files_over);
    send("XdndLeave", 0, 0, 0);
    all = f.events();
    CHECK(all.size() == 1 && all[0].type == EventType::files_leave);

    send("XdndEnter", 5L << 24, static_cast<long>(list), 0);
    send("XdndPosition", 0, place, 0);
    CHECK(f.told(x11::client_message, e));
    f.events();
    f.x.XSetSelectionOwner(f.other, selection, f.mine, 0);
    send("XdndDrop", 0, 0, 0);
    CHECK(f.told(x11::selection_request, e) && e.request.target == list);
    const x11::SelectionRequestEvent r = e.request;
    const std::string links = "# a comment\r\nfile:///tmp/a%20b.png\r\nfile://host/%E7%B5%B5.png\r\nhttp://x/y\r\n";
    f.x.XChangeProperty(f.other, r.requestor, r.property, list, 8, 0, reinterpret_cast<const unsigned char *>(links.data()),
                        static_cast<int>(links.size()));
    x11::XEvent answer;
    answer.selection.type = x11::selection_notify;
    answer.selection.window = r.requestor;
    answer.selection.selection = r.selection;
    answer.selection.target = r.target;
    answer.selection.property = r.property;
    f.x.XSendEvent(f.other, r.requestor, 0, 0, &answer);
    f.x.XFlush(f.other);
    CHECK(f.told(x11::client_message, e) && e.message.message_type == f.atom("XdndFinished") && e.message.data[1] == 1);
    all = f.events();
    CHECK(all.size() == 1 && all[0].type == EventType::files_drop && all[0].text == "/tmp/a b.png\n/\xE7\xB5\xB5.png");
}

TEST(the_loop_sleeps_and_wakes) {
    Fixture f;
    if (!f) return;
    double start = f.system->now();
    f.system->wait(0.05);
    CHECK(f.system->now() - start < 5.0);
    f.system->wake();
    f.system->wait(-1.0);                             // returns, or the test hangs
    CHECK(!f.system->open_url("/bin/ls"));
    CHECK(!f.system->open_url("file:///etc/passwd"));
}

/* Programs that stand for the desktop's own. */
TEST(files_and_links_go_to_the_desktops_programs) {
    Fixture f;
    if (!f) return;
    char folder[] = "/tmp/finlet-test-XXXXXX";
    CHECK(mkdtemp(folder) != nullptr);
    const std::string at = folder, path = std::getenv("PATH");
    auto program = [&](const char *name, const char *does) {
        const std::string file = at + "/" + name;
        std::ofstream(file) << "#!/bin/sh\n" << does << "\n";
        chmod(file.c_str(), 0700);
    };
    auto written = [&] {
        std::ifstream in(at + "/said");
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    setenv("PATH", (at + ":" + path).c_str(), 1);
    setenv("FINLET_SAID", (at + "/said").c_str(), 1);
    program("zenity", "for a in \"$@\"; do echo \"$a\" >> \"$FINLET_SAID\"; done; echo '/some where/picture'");
    program("xdg-open", "printf %s \"$1\" > \"$FINLET_SAID.url\"; mv \"$FINLET_SAID.url\" \"$FINLET_SAID\"");
    unsetenv("XDG_CURRENT_DESKTOP");
    const FileFilter filters[] = {{"Images", "*.png;*.jpg"}};
    FileDialog d;
    d.ask = FileDialog::Ask::save;
    d.title = "Save it";
    d.extension = "png";
    d.filters = filters;
    auto answer = f.system->ask_file(d);
    CHECK(answer.has_value() && *answer == "/some where/picture.png");
    CHECK(written() == "--file-selection\n--save\n--confirm-overwrite\n--title=Save it\n--file-filter=Images | *.png *.jpg\n");
    // Of a file that is there under the whole name, it is asked: no, so the dialog comes again.
    unlink((at + "/said").c_str());
    std::ofstream(at + "/a.png") << "x";
    program("zenity", "for a in \"$@\"; do case \"$a\" in --question) echo no >> \"$FINLET_SAID\"; exit 1;; esac; done\n"
                      "if [ -e \"$FINLET_SAID\" ]; then echo /other.png; else echo \"${FINLET_SAID%/said}/a\"; fi");
    answer = f.system->ask_file(d);
    CHECK(answer.has_value() && *answer == "/other.png" && written() == "no\n");
    unlink((at + "/said").c_str());
    program("zenity", "for a in \"$@\"; do case \"$a\" in --question) exit 0;; esac; done\n"
                      "echo \"${FINLET_SAID%/said}/a\"");
    answer = f.system->ask_file(d);
    CHECK(answer.has_value() && *answer == at + "/a.png");
    program("zenity", "exit 1");                      // the user gave up
    CHECK(!f.system->ask_file(d).has_value());
    unlink((at + "/said").c_str());

    // Several files, and a folder, from where the program says; with either program.
    const char *several = "for a in \"$@\"; do echo \"$a\" >> \"$FINLET_SAID\"; done; printf '/a b\\n/c\\n'";
    program("zenity", several);
    program("kdialog", several);
    d = {};
    d.ask = FileDialog::Ask::open_several;
    d.folder = "/start";
    d.file_name = "not used";
    d.filters = filters;
    CHECK((f.system->ask_files(d) == Vector<std::string>{"/a b", "/c"}));
    CHECK(written() == "--file-selection\n--multiple\n--separator=\n\n--filename=/start/\n--file-filter=Images | *.png *.jpg\n");
    unlink((at + "/said").c_str());
    setenv("XDG_CURRENT_DESKTOP", "KDE", 1);
    CHECK((f.system->ask_files(d) == Vector<std::string>{"/a b", "/c"}));
    CHECK(written() == "--getopenfilename\n/start/\nImages (*.png *.jpg)\n--multiple\n--separate-output\n");
    unlink((at + "/said").c_str());
    program("kdialog", "for a in \"$@\"; do echo \"$a\" >> \"$FINLET_SAID\"; done; echo /folder");
    d.ask = FileDialog::Ask::folder;
    CHECK(f.system->ask_file(d) == "/folder" && written() == "--getexistingdirectory\n/start/\n");
    unlink((at + "/said").c_str());
    unsetenv("XDG_CURRENT_DESKTOP");
    program("zenity", "for a in \"$@\"; do echo \"$a\" >> \"$FINLET_SAID\"; done; echo /folder");
    CHECK(f.system->ask_file(d) == "/folder" && written() == "--file-selection\n--directory\n--filename=/start/\n");
    unlink((at + "/said").c_str());
    CHECK(f.system->open_url("https://example.com/?a=$(b)&c"));
    CHECK(f.until([&] { return written() == "https://example.com/?a=$(b)&c"; }));
    setenv("PATH", path.c_str(), 1);
    for (const char *name : {"zenity", "kdialog", "xdg-open", "said", "a.png"}) unlink((at + "/" + name).c_str());
    rmdir(folder);
}

/* What only a window manager's windows do. */
TEST(ordinary_windows) {
    Fixture f(true);
    if (!f) return;
    CHECK_NEAR(f.system->window_size(0).x, 300, 1);
    f.system->focus_window(0);
    CHECK(f.until([&] { return f.focused; }));
    f.system->set_window_rect(0, {120, 130, 400, 250});
    CHECK(f.until([&] { return std::fabs(f.system->window_size(0).x - 400) <= 1; }));
    f.until([] { return false; }, 0.5);               // (it may still be on its way)
    WindowId tool = f.system->create_window({.title = "tool", .rect = {30, 40, 120, 80}, .parent = 0, .tool = true});
    WindowId menu = f.system->create_window({.rect = {5, 6, 70, 90}, .parent = tool, .popup = true});
    CHECK(f.until([&] { return f.system->window_shown(tool) && f.system->window_shown(menu); }));
    // (Where the window manager puts them, by a frame's width or so; menus are placed by nobody else.)
    CHECK(f.until([&] { return std::fabs(f.between(tool, 0).x - 30) < 60 && std::fabs(f.between(tool, 0).y - 40) < 60; }));
    f.until([&] { return std::fabs(f.between(menu, tool).x - 5) <= 1; });
    CHECK_NEAR(f.between(menu, tool).x, 5, 1);
    CHECK_NEAR(f.between(menu, tool).y, 6, 1);
    const basic::Vec2 was = f.between(tool, 0);
    f.system->set_window_rect(tool, {60, 70, 120, 80});
    CHECK(f.until([&] { return std::fabs(f.between(tool, 0).x - was.x - 30) <= 1 && std::fabs(f.between(menu, tool).x - 5) <= 1; }));
    x11::XEvent e;
    e.message.type = x11::client_message;
    e.message.message_type = f.atom("WM_PROTOCOLS");
    e.message.format = 32;
    e.message.data[0] = static_cast<long>(f.atom("WM_DELETE_WINDOW"));
    CHECK_EQ(f.send(e, EventType::window_close).size(), 1);
    CHECK(f.system->window_shown(0));                 // the program closes it
}

TEST(the_system_has_fonts) {
    Vector<SystemFont> all = system_ui_fonts();
    std::printf("  %d fonts\n", static_cast<int>(all.size()));
    CHECK(!all.empty());
    CHECK(system_monospace_font().has_value());
}
