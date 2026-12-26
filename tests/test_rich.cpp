#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/form.hpp"
#include "finlet/rich.hpp"
#include "finlet/theme.hpp"

using namespace controls;

namespace {

/* (Without a font a character is 0.55 of the size wide: 5.5 here.) */
struct Page {
    Ui ui;
    Root *root = nullptr;
    double now = 0.0;
    Page() {
        ui.set_window(0, vec2(400, 300), 1);
        ui.tree().set_default_theme(default_theme(ui.tree().styles()));
        root = &make<Root>(ui);
        root->show();
    }
    void frame() { ui.frame(now += 0.016); }
    void send(EventType type, float x, float y) {
        Event e;
        e.type = type;
        e.pos = {x, y};
        e.time = now;
        if (type != EventType::pointer_move) e.button = PointerButton::left;
        ui.handle(e);
    }
    void click(float x, float y) {
        send(EventType::pointer_move, x, y);
        send(EventType::pointer_down, x, y);
        send(EventType::pointer_up, x, y);
    }
    void key(Key k) {
        Event e;
        e.key = k;
        e.time = now;
        e.type = EventType::key_down;
        ui.handle(e);
        e.type = EventType::key_up;
        ui.handle(e);
    }
};

std::string marks(std::string_view markup) {
    std::string out;
    for (const TextSpan &s : parse_markup(markup)) {
        out += '[';
        if (s.bold) out += 'b';
        if (s.italic) out += 'i';
        if (s.code) out += 'c';
        if (s.strike) out += 's';
        if (s.underline == Underline::line) out += 'u';
        if (!s.link.empty()) out += "(" + s.link + ")";
        out += ":" + s.text + "]";
    }
    return out;
}

}  // namespace

TEST(rich_markup) {
    CHECK(marks("a **b** c") == std::string("[:a ][b:b][: c]"));
    CHECK(marks("**b *bi* b**") == std::string("[b:b ][bi:bi][b: b]"));
    CHECK(marks("`a**b**`~~x~~__y__") == std::string("[c:a**b**][s:x][u:y]"));
    CHECK(marks("***x*** **a *b***") == std::string("[bi:x][: ][b:a ][bi:b]"));
    CHECK(marks("[one **two**](u)!") == std::string("[(u):one ][b(u):two][:!]"));
    // What is no mark is text.
    CHECK(marks("2 * 3 * 4") == std::string("[:2 * 3 * 4]"));
    CHECK(marks("**open, *too") == std::string("[:**open, *too]"));
    CHECK(marks("\\*a\\* [b] (c) ``.") == std::string("[:*a* [b] (c) ``.]"));
    CHECK(marks("[](u) []() [a]()") == std::string("[:[](u) []() [a]()]"));
    CHECK(marks("").empty());
}

TEST(rich_layout) {
    Page p;
    auto &t = p.root->add<RichText>("aaaa **bbbb** cccc");
    t->set_style(p.ui.styles().find("text_size"), 10.0f);
    const auto high = [&t](std::optional<float> width) { return as<basic::Vec2>(t.measure(width)).y; };
    // It asks for no width; 14 characters of 5.5 fit into one line.
    CHECK_EQ(as<basic::Vec2>(t.measure(std::nullopt)).x, 0.0f);
    CHECK_EQ(high(std::nullopt), 10.0f);
    CHECK_EQ(high(14 * 5.5f), 10.0f);
    CHECK_EQ(high(14 * 5.5f - 1.0f), 22.5f);
    // The spaces at a break take no room.
    CHECK_EQ(high(9 * 5.5f), 22.5f);
    CHECK_EQ(high(9 * 5.5f - 1.0f), 35.0f);
    // A word goes through spans, and does not break where they meet.
    t.set_markup("aa bb**bb**bb");
    CHECK_EQ(high(6 * 5.5f), 22.5f);
    CHECK_EQ(high(6 * 5.5f - 1.0f), 35.0f);
    // One that is too wide alone breaks anywhere; a line feed always does.
    t.set_markup("**aaaaaaaa**\n\nb");
    CHECK_EQ(high(25.0f), 10.0f + 3 * 12.5f);
    CHECK_EQ(high(1.0f), 10.0f + 9 * 12.5f);
    // A line is as high as the biggest of it.
    t.set_spans({{.text = "a"}, {.text = "b", .size = 30.0f}});
    CHECK_EQ(as<basic::Vec2>(t.measure(std::nullopt)).y, 30.0f);
    t.set_spans({});
    CHECK_EQ(as<basic::Vec2>(t.measure(std::nullopt)).y, 10.0f);
}

TEST(rich_links) {
    Page p;
    auto &t = p.root->add<RichText>("ab [cd](one) [ef](two)");
    t->set_style(p.ui.styles().find("text_size"), 10.0f);
    t->set_position(vec2(0, 0));
    t->set_size(vec2(200, 20));
    std::vector<std::string> heard;
    t.on_link = [&heard](const std::string &link) { heard.push_back(link); };
    p.frame();
    CHECK(!t.link_at(vec2(3, 5)));
    CHECK(t.link_at(vec2(18, 5)) && *t.link_at(vec2(18, 5)) == std::string("one"));
    p.click(3, 5);
    CHECK(heard.empty());
    p.click(18, 5);
    CHECK((heard == std::vector<std::string>{"one"}));
    p.frame();
    // By the keys.
    p.ui.router().focus(t.control());
    p.key(Key::right);
    p.key(Key::enter);
    p.key(Key::left);
    p.key(Key::enter);
    CHECK((heard == std::vector<std::string>{"one", "two", "one"}));
    // What hears a link may change the text.
    t.on_link = [&t](const std::string &) { t.set_markup("gone"); };
    p.click(18, 5);
    CHECK(t.text() == std::string("gone") && !t->focusable());
    p.frame();
}

TEST(rich_file) {
    Page p;
    auto &a = p.root->add<RichText>("some **bold** text");
    std::string text = save_form(a);
    CHECK(text.find("\"markup\"") != text.npos && text.find("spans") == text.npos);
    a.set_spans({{.text = "wrong", .underline = Underline::wavy, .underline_color = rgba8(255, 0, 0), .link = "x"}, {.text = " right"}});
    text = save_form(a);
    CHECK(text.find("markup") == text.npos && text.find("focusable") == text.npos);
    Form f = load_form(p.ui, text);
    auto *b = f.root ? f.root->as<RichText>() : nullptr;
    CHECK(b && b->spans() == a.spans());
    CHECK(set_field(a, "align", std::string("right")));
    CHECK_EQ(a.spans().size(), std::size_t{2});
    CHECK(set_field(a, "markup", std::string("*new*")));
    CHECK(a.text() == std::string("new"));
    p.root->add_child(*b);
    p.frame();
}
