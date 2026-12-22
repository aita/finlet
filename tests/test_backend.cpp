/* The backend interfaces can be implemented as declared, and a renderer sees a
   frame's texture requests before its lists. */
#include <string>
#include <vector>

#include "check.hpp"
#include "finlet/backend.hpp"
#include "finlet/input.hpp"

using namespace finlet;

namespace {

class RecordingRenderer final : public Renderer {
public:
    std::vector<std::string> log;
    void render(const Frame &frame) override {
        for (const TextureRequest &t : frame.textures)
            log.push_back(t.kind == TextureRequest::Kind::create ? "create" : "texture");
        for (const DrawData &window : frame.windows)
            for (const DrawList *list : window.lists)
                log.push_back("window " + std::to_string(window.window) + " list " +
                              std::to_string(list->commands().size()));
    }
};

class HeadlessPlatform final : public Platform {
public:
    std::string clipboard;
    std::vector<Event> answers;   // what the platform side would push into Finlet
    Cursor cursor = Cursor::arrow;
    bool text_on = false;
    TextInputKind text_kind = TextInputKind::text;
    PlatformCapabilities capabilities() const override { return {}; }
    void request_clipboard_text(WindowId window) override {
        Event e;
        e.type = EventType::clipboard_text;
        e.window = window;
        e.text = clipboard;
        answers.push_back(e);
    }
    void set_clipboard_text(std::string_view text) override { clipboard = text; }
    void set_cursor(WindowId, Cursor c) override { cursor = c; }
    void start_text_input(WindowId, TextInputKind kind, basic::Rect) override {
        text_on = true;
        text_kind = kind;
    }
    void stop_text_input(WindowId) override { text_on = false; }
    basic::Rect work_area(WindowId) override { return {0, 0, 800, 600}; }
    WindowId create_window(const WindowDesc &) override { return 0; }
    void destroy_window(WindowId) override {}
    void set_window_rect(WindowId, basic::Rect) override {}
    void set_window_title(WindowId, std::string_view) override {}
    void focus_window(WindowId) override {}
    bool open_url(std::string_view) override { return false; }
    void wake() override {}
};

}  // namespace

TEST(renderer_gets_textures_then_lists) {
    DrawList dl;
    dl.fill_rect(rect(0, 0, 2, 2), rgba8(0, 0, 0));
    const std::uint8_t pixel[4] = {255, 255, 255, 255};
    Frame frame;
    frame.textures.push_back({TextureRequest::Kind::create, TextureId::finlet_texture(1),
                              TextureFormat::rgba8, 0, 0, 1, 1, pixel, 4});
    frame.windows.push_back({0, {100, 50}, 1.0f, {&dl}});
    frame.windows.push_back({2, {40, 30}, 2.0f, {&dl}});
    RecordingRenderer r;
    Renderer &as_interface = r;
    as_interface.render(frame);
    CHECK_EQ(r.log.size(), 3);
    CHECK(r.log[0] == "create");
    CHECK(r.log[1] == "window 0 list 1");
    CHECK(r.log[2] == "window 2 list 1");
}

TEST(platform_services) {
    HeadlessPlatform p;
    Platform &as_interface = p;
    as_interface.set_clipboard_text("コピー");
    as_interface.request_clipboard_text(3);
    CHECK_EQ(p.answers.size(), 1);
    CHECK(p.answers[0].type == EventType::clipboard_text);
    CHECK_EQ(p.answers[0].window, 3);
    CHECK(p.answers[0].text == "コピー");
    as_interface.set_cursor(0, Cursor::text);
    CHECK(p.cursor == Cursor::text);
    as_interface.start_text_input(0, TextInputKind::multiline, {1, 2, 1, 16});
    CHECK(p.text_on && p.text_kind == TextInputKind::multiline);
    as_interface.stop_text_input(0);
    CHECK(!p.text_on);
    CHECK(!as_interface.capabilities().windows);
}

TEST(event_defaults) {
    Event e;
    CHECK(e.window == 0);
    CHECK(e.pointer == 0);
    CHECK(e.button == PointerButton::none);
    CHECK(e.kind == PointerKind::mouse);
    CHECK(e.key == Key::unknown);
    CHECK_EQ(e.mods, mod_none);
    CHECK(e.text.empty());
}
