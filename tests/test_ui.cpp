#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/ui.hpp"

using namespace controls;

namespace {

struct Calls : Platform {
    std::vector<std::string> log;
    PlatformCapabilities capabilities() const override { return {}; }
    void request_clipboard_text(WindowId w) override { log.push_back("paste " + std::to_string(w)); }
    void set_clipboard_text(std::string_view t) override { log.push_back("copy " + std::string(t)); }
    void set_cursor(WindowId w, Cursor c) override {
        log.push_back("cursor " + std::to_string(w) + " " + std::to_string(static_cast<int>(c)));
    }
    void start_text_input(WindowId w, TextInputKind, basic::Rect r) override {
        log.push_back("type " + std::to_string(w) + " " + std::to_string(static_cast<int>(r.x)));
    }
    void stop_text_input(WindowId w) override { log.push_back("stop " + std::to_string(w)); }
    basic::Rect work_area(WindowId) override { return {}; }
    WindowId create_window(const WindowDesc &) override { return 0; }
    void destroy_window(WindowId) override {}
    void set_window_rect(WindowId, basic::Rect) override {}
    void set_window_title(WindowId, std::string_view) override {}
    void focus_window(WindowId) override {}
    bool open_url(std::string_view) override { return false; }
    void wake() override {}
    std::vector<std::string> take() { return std::exchange(log, {}); }
};
using Log = std::vector<std::string>;

struct Typed : ControlDelegate {
    std::string text;
    bool event(Control &, const ControlEvent &e) override {
        if (e.kind == ControlEventKind::text && e.phase == Phase::target) text += e.text;
        return e.kind == ControlEventKind::text;
    }
};

Event pointer(EventType type, WindowId w, float x, float y) {
    Event e;
    e.type = type;
    e.window = w;
    e.pos = {x, y};
    if (type != EventType::pointer_move) e.button = PointerButton::left;
    return e;
}

}  // namespace

TEST(ui_many_windows) {
    Typed typed;
    Calls calls;
    Ui ui(&calls);
    ui.set_window(0, vec2(200, 100), 1);
    ui.set_window(3, vec2(300, 200), 2);
    for (WindowId w : {0u, 3u}) {
        Control &root = ui.tree().create(LayoutKind::panel);
        root.set_anchor(Anchor::full());
        root.set_style(style::background, rgba8(1, 2, 3));
        CHECK(ui.router().add_root(root, w));
        Control &field = ui.tree().create(LayoutKind::place, &typed);
        field.set_position(vec2(10, 10));
        field.set_size(vec2(50, 20));
        field.set_focusable(true);
        field.set_cursor(Cursor::text);
        ui.tree().add_child(root, field);
        ui.set_text_input(field, TextInputKind::text, rect(5, 0, 1, 20));
    }
    const Frame &f = ui.frame(0);
    CHECK_EQ(f.windows.size(), 2);
    CHECK_EQ(f.windows[1].window, 3);
    CHECK_EQ(f.windows[1].scale, 2);
    CHECK_EQ(f.windows[1].lists[0]->vertices().size(), 4);
    calls.take();

    // The shape is that window's; so are the focus and the typing.
    ui.handle(pointer(EventType::pointer_move, 3, 15, 15));
    ui.handle(pointer(EventType::pointer_down, 3, 15, 15));
    ui.handle(pointer(EventType::pointer_up, 3, 15, 15));
    ui.frame(1);
    CHECK((calls.take() == Log{"cursor 3 1", "type 3 15"}));
    ui.frame(2);
    CHECK(calls.take().empty());
    Control &field = *ui.router().focused(3);
    ui.set_text_input(field, TextInputKind::text, rect(9, 0, 1, 20));
    ui.frame(3);
    CHECK((calls.take() == Log{"type 3 19"}));
    // It ends and goes on at once: the platform hears of both.
    ui.stop_text_input(field);
    ui.set_text_input(field, TextInputKind::text, rect(9, 0, 1, 20));
    ui.frame(3);
    CHECK((calls.take() == Log{"stop 3", "type 3 19"}));

    // The clipboard's answer goes to the control that asked.
    CHECK(ui.paste(field));
    Event answer;
    answer.type = EventType::clipboard_text;
    answer.window = 3;
    answer.text = "hello";
    CHECK(ui.handle(answer));
    CHECK(typed.text == "hello");
    CHECK(!ui.handle(answer));    // (nobody asked again)
    CHECK((calls.take() == Log{"paste 3"}));
    ui.router().clear_focus(3);
    ui.handle(pointer(EventType::pointer_move, 3, 100, 100));
    ui.frame(4);
    CHECK((calls.take() == Log{"cursor 3 0", "stop 3"}));

    ui.set_window_shown(0, false);
    CHECK_EQ(ui.frame(5).windows.size(), 1);
    ui.forget_window(3);
    CHECK(!ui.has_window(3));
    CHECK(ui.frame(6).windows.empty());
}

TEST(ui_copies_pictures) {
    Bitmap b(3, 2);
    b.set_pixel(0, 0, rgba8(255, 0, 0, 255));
    b.set_pixel(2, 1, rgba8(0, 0, 255, 128));
    const auto decode = [](const std::string &file) {
        return Bitmap::decode({reinterpret_cast<const std::uint8_t *>(file.data()), file.size()});
    };
    {
        Ui ui;    // without a platform
        ui.ask_image();
        CHECK(ui.take_image() == "");
        CHECK(!ui.take_image());
        CHECK(!ui.copy_image(Bitmap()) && ui.copy_image(b));
        ui.ask_image();
        const std::optional<std::string> file = ui.take_image();
        CHECK(file && std::ranges::equal(decode(*file).pixels(), b.pixels()));
        ui.copy("text");
        ui.ask_image();
        CHECK(ui.take_image() == "");
    }
    Calls none;    // a platform that has no pictures
    Ui without(&none);
    without.ask_image();
    CHECK(without.take_image() == "" && !without.copy_image(b));

    struct Pictures : Calls {
        std::string png, bmp;
        bool asked = false;
        bool request_clipboard_image(WindowId) override { return asked = true; }
        bool set_clipboard_image(const ClipboardImage &i) override {
            png = i.png;
            bmp = i.bmp;
            return true;
        }
    } pictures;
    Ui ui(&pictures);
    CHECK(ui.copy_image(b));
    CHECK(std::ranges::equal(decode(pictures.png).pixels(), b.pixels()));
    const Bitmap flat = decode(pictures.bmp);    // on white
    CHECK(flat.width() == 3 && flat.height() == 2);
    const auto is = [&](std::size_t at, int red, int green, int blue) {
        const std::uint8_t *p = flat.pixels().data() + 4 * at;
        return p[0] == red && p[1] == green && p[2] == blue && p[3] == 255;
    };
    CHECK(is(0, 255, 0, 0) && is(1, 255, 255, 255) && is(5, 127, 127, 255));
    ui.ask_image();
    CHECK(pictures.asked && !ui.take_image());
    Event answer;
    answer.type = EventType::clipboard_image;
    answer.text = pictures.png;
    CHECK(ui.handle(answer));
    CHECK(ui.take_image() == pictures.png);
}

TEST(ui_clipboard_of_its_own) {
    Typed typed;
    Ui ui;
    ui.set_window(0, vec2(200, 100), 1);
    Control &c = ui.tree().create(LayoutKind::place, &typed);
    c.set_focusable(true);
    c.set_size(vec2(10, 10));
    ui.router().add_root(c);
    CHECK(!ui.paste(c));    // without the focus
    CHECK(ui.router().focus(c));
    ui.copy("abc");
    CHECK(ui.paste(c));
    ui.frame(0);
    ui.frame(1);
    CHECK(typed.text == "abc");
}

TEST(windows_may_come_and_go_while_a_frame_is_drawn) {
    struct Opens : ControlDelegate {
        Ui *ui = nullptr;
        void draw(Control &, Painter &p) override {
            for (WindowId w = 10; w < 40; ++w) ui->set_window(w, vec2(10, 10), 1.0f);
            ui->forget_window(0);
            ui->forget_window(1);
            ui->forget_window(39);
            CHECK(ui->frame(0.0).windows.size() < 2);    // (not again)
            p.fill_rect(rect(0, 0, 5, 5), rgba8(1, 2, 3));
        }
    } opens;
    Ui ui;
    opens.ui = &ui;
    ui.set_window(0, vec2(100, 100), 1.0f);
    ui.set_window(1, vec2(100, 100), 1.0f);
    ui.router().add_root(ui.tree().create(LayoutKind::place, &opens), 0);
    const Frame &f = ui.frame(0.0);
    CHECK(!ui.has_window(0) && !ui.has_window(1) && !ui.has_window(39) && ui.has_window(38));
    CHECK_EQ(f.windows.size(), 29u);
    for (const DrawData &d : f.windows) CHECK(d.window >= 10 && d.window < 39 && !d.lists.empty() && d.lists[0]->indices().empty());
}

TEST(a_platform_may_answer_at_once) {
    struct Eager : Calls {
        Ui *ui = nullptr;
        void set_cursor(WindowId w, Cursor c) override {
            Calls::set_cursor(w, c);
            for (WindowId n = 10; n < 30; ++n) ui->set_window(n, vec2(10, 10), 1.0f);
            ui->forget_window(w);
        }
    } eager;
    Ui ui(&eager);
    eager.ui = &ui;
    ui.set_window(0, vec2(100, 100), 1.0f);
    Control &c = ui.tree().create();
    c.set_size(vec2(50, 50));
    c.set_cursor(Cursor::text);
    ui.router().add_root(c, 0);
    ui.handle(pointer(EventType::pointer_move, 0, 5, 5));
    ui.frame(0.0);
    CHECK(!ui.has_window(0) && ui.has_window(10));
}
