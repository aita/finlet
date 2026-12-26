#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/fields.hpp"
#include "finlet/form.hpp"
#include "finlet/theme.hpp"
#include "font.hpp"

using namespace controls;

namespace {

constexpr std::uint16_t cmd = mod_ctrl | mod_primary;

struct Program {
    Ui ui;
    VBox *column = nullptr;
    double now = 0.0;
    std::vector<std::uint8_t> font = test_font::latin();

    Program() {
        ui.set_window(0, vec2(400, 300), 1);
        ui.tree().set_default_theme(default_theme(ui.tree().styles()));
        ui.fonts().set_default_font(ui.fonts().add(font));
        Root &root = make<Root>(ui);
        root.show();
        column = &root.add<VBox>();
        column->control().set_anchor(Anchor::full());
    }
    void frame(double by = 0.016) { ui.frame(now += by); }
    void send(EventType type, float x, float y, std::uint16_t mods = mod_none) {
        Event e;
        e.type = type;
        e.pos = {x, y};
        e.time = now;
        e.mods = mods;
        if (type != EventType::pointer_move) e.button = PointerButton::left;
        ui.handle(e);
    }
    void click(float x, float y) {
        send(EventType::pointer_move, x, y);
        send(EventType::pointer_down, x, y);
        send(EventType::pointer_up, x, y);
    }
    basic::Rect where(const Widget &w) {
        frame();
        return as<basic::Rect>(w->window_rect());
    }
    void click(const Widget &w, float x = 0.5f) {
        const basic::Rect r = where(w);
        click(r.x + r.w * x, r.y + r.h * 0.5f);
    }
    void key(Key k, std::uint16_t mods = mod_none, char32_t c = 0) {
        frame();
        Event e;
        e.key = k;
        e.mods = mods;
        e.codepoint = c;
        e.time = now;
        e.type = EventType::key_down;
        ui.handle(e);
        e.type = EventType::key_up;
        ui.handle(e);
    }
    void letter(char c, std::uint16_t mods = cmd) {
        key(static_cast<Key>(static_cast<int>(Key::a) + (c - 'a')), mods, static_cast<char32_t>(c));
    }
    void type(const std::string &text) {
        frame();
        Event e;
        e.type = EventType::text;
        e.text = text;
        e.time = now;
        ui.handle(e);
    }
    void compose(const std::string &text, int cursor = 0) {
        frame();
        Event e;
        e.type = EventType::composition;
        e.text = text;
        e.cursor = cursor;
        e.time = now;
        ui.handle(e);
        frame();
    }
    void focus(const Widget &w) {
        frame();
        CHECK(ui.router().focus(w.control()));
    }
};

const std::string japan = "\xE6\x97\xA5", nihon = "\xE6\x97\xA5\xE6\x9C\xAC";    // (one and two kanji)
const std::string go = "\xE8\xAA\x9E", kana = "\xE3\x81\xAB\xE3\x81\xBB";

}  // namespace

TEST(fields_text_is_typed_and_edited) {
    Program p;
    auto &t = p.column->add<TextInput>();
    std::string heard;
    t.on_change = [&](const std::string &s) { heard += s + "|"; };
    t.on_submit = [&](const std::string &s) { heard += "=" + s; };
    p.click(t);
    p.type("a");
    p.type("b");
    p.type(japan);
    CHECK(t.text() == "ab" + japan && heard == "a|ab|ab" + japan + "|");
    p.key(Key::backspace);
    p.key(Key::home);
    p.key(Key::right, mod_shift);
    CHECK(t.selection() == std::make_pair(std::size_t{0}, std::size_t{1}) && t.selected_text() == "a");
    p.type("xyz w");
    CHECK(t.text() == "xyz wb" && t.caret() == 5);
    p.key(Key::left, cmd);
    CHECK_EQ(t.caret(), 4);
    p.letter('z');
    CHECK(t.text() == "ab" && t.selected_text() == "a");
    p.letter('y');
    CHECK(t.text() == "xyz wb");
    p.letter('z');
    p.letter('z', cmd | mod_shift);
    CHECK(t.text() == "xyz wb");
    p.letter('a');
    p.letter('x');
    CHECK(t.text().empty());
    p.letter('v');
    p.frame();
    CHECK(t.text() == "xyz wb" && t.caret() == 6);
    p.letter('a');
    p.letter('c');
    p.key(Key::end);
    p.letter('v');
    p.frame();
    CHECK(t.text() == "xyz wbxyz wb");
    heard.clear();
    p.key(Key::enter);
    CHECK(heard == "=xyz wbxyz wb");
    // Typing is undone in one step.
    t.set_text("");
    p.type("o");
    p.type("k");
    CHECK(t.undo() && t.text().empty() && !t.undo());
    CHECK(t.redo() && t.text() == "ok");
}

TEST(fields_text_keeps_characters_whole) {
    Program p;
    auto &t = p.column->add<TextInput>(nihon + " ab");
    p.focus(t);
    p.key(Key::home);
    p.key(Key::right);
    CHECK_EQ(t.caret(), 3);
    p.key(Key::delete_);
    CHECK(t.text() == japan + " ab");
    p.key(Key::right, cmd);
    p.key(Key::left);
    CHECK_EQ(t.caret(), 3);
    p.key(Key::backspace, cmd);
    CHECK(t.text() == " ab");
    t.max_length = 3;
    t.set_text("");
    p.type(nihon + go + "xy");
    CHECK(t.text() == nihon + go);
    t.select(1, 2);    // (inside a character: at its start)
    CHECK(t.selected_text().empty() && t.caret() == 0);
    p.type("\r\na\tb\n");
    CHECK(t.text() == nihon + go);    // (full)
}

TEST(fields_text_is_composed_and_hidden) {
    Program p;
    auto &t = p.column->add<TextInput>();
    auto &other = p.column->add<Button>("other");
    p.click(t);
    p.compose(kana, 2);
    CHECK(t.composition() == kana && t.text().empty());
    p.key(Key::backspace);
    CHECK(t.composition() == kana);
    p.type(nihon);
    CHECK(t.composition().empty() && t.text() == nihon);

    // What is composed comes in where the user goes on elsewhere.
    t.set_text("ab");
    t.select(2, 2);
    p.compose(kana, 2);
    p.click(t, 0.01f);
    CHECK(t.text() == "ab" + kana && t.composition().empty());
    p.compose("n", 1);
    p.click(other);
    CHECK(t.text() == "nab" + kana && t.composition().empty());

    t.password = true;
    t.set_text(nihon + "c");
    p.focus(t);
    p.letter('a');
    p.letter('c');    // (a password is not copied)
    p.key(Key::end);
    p.letter('v');
    p.frame();
    CHECK(t.text() == nihon + "c");
    p.key(Key::home);
    p.key(Key::right);
    CHECK_EQ(t.caret(), 3);
    p.click(t, 0.99f);
    CHECK_EQ(t.caret(), 7);
}

TEST(fields_text_of_several_lines) {
    Program p;
    auto &t = p.column->add<TextInput>("one\ntwo");
    t.multiline = true;
    p.focus(t);
    t.select(1, 1);
    p.key(Key::down);
    CHECK_EQ(t.caret(), 5);
    p.key(Key::end);
    p.key(Key::enter);
    p.type("three");
    CHECK(t.text() == "one\ntwo\nthree");
    p.key(Key::up);
    p.key(Key::home);
    CHECK_EQ(t.caret(), 4);
    p.key(Key::page_down);
    p.key(Key::end, cmd);
    CHECK_EQ(t.caret(), t.text().size());
    p.type("\r\n4\r5\n6\n7\n8");
    CHECK(t.text() == "one\ntwo\nthree\n4\n5\n6\n7\n8");
    const basic::Rect r = p.where(t);
    Event wheel;
    wheel.type = EventType::wheel;
    wheel.pos = {r.x + 5, r.y + 5};
    wheel.delta = {0.0f, 100.0f};
    p.ui.handle(wheel);
    p.frame();
    p.click(r.x + 9, r.y + 10);    // the first line shows again
    CHECK(t.caret() <= 3);
    p.send(EventType::pointer_move, r.x + 9, r.y + 30);
    p.send(EventType::pointer_down, r.x + 9, r.y + 30);
    p.send(EventType::pointer_move, r.x + 200, r.y + 30);
    p.send(EventType::pointer_up, r.x + 200, r.y + 30);
    CHECK(t.selected_text().ends_with("two") || t.selected_text().ends_with("wo"));
}

TEST(fields_text_selects_words_and_blinks) {
    Program p;
    auto &t = p.column->add<TextInput>("hello there");
    const basic::Rect r = p.where(t);
    p.click(r.x + 12, r.y + r.h * 0.5f);
    p.click(r.x + 12, r.y + r.h * 0.5f);
    CHECK(t.selected_text() == "hello");
    p.click(r.x + 12, r.y + r.h * 0.5f);
    CHECK(t.selected_text() == "hello there");
    p.frame();
    CHECK(p.ui.next_frame() && *p.ui.next_frame() > p.now && *p.ui.next_frame() <= p.now + 0.54);
    p.ui.router().clear_focus();
    p.frame();
    CHECK(!p.ui.next_frame());
}

TEST(fields_numbers) {
    Program p;
    std::vector<double> heard;
    auto &n = p.column->add<NumberField>(1.5, 0.0, 10.0, 0.5, 2, [&](double v) { heard.push_back(v); });
    auto &s = p.column->add<SpinBox>(3.0, 0.0, 5.0);
    p.click(n);
    CHECK(n.text() == "1.50");
    p.key(Key::up);
    CHECK(n.value() == 2.0 && heard == std::vector<double>{2.0} && n.text() == "2.00");
    n.select_all();
    p.type("7x");
    CHECK(n.text() == "7" && n.value() == 7.0);
    p.type("0");
    CHECK(n.value() == 7.0);    // 70 is too much: not taken
    p.key(Key::enter);
    CHECK(n.text() == "7.00" && !n.editing());
    p.key(Key::down, mod_shift);
    CHECK(n.value() == 2.0);
    const basic::Rect r = p.where(s);
    for (int i = 0; i < 3; ++i) p.click(r.x + r.w - 10, r.y + r.h * 0.5f);
    CHECK(s.value() == 5.0 && !s.editing());
    p.click(r.x + r.w - 30, r.y + r.h * 0.5f);
    CHECK(s.value() == 4.0 && s.text() == "4");
    CHECK(number_text(-0.4, 0) == "0" && number_text(2.5, 0) == "2");
}

TEST(fields_spin_box_repeats_and_may_end_while_held) {
    Program p;
    auto &inside = p.column->add<VBox>();
    auto &s = inside.add<SpinBox>(0.0, 0.0, 100.0);
    int edits = 0;
    s.on_edit_begin = [&] { ++edits; };
    s.on_value = [&](double v) {
        if (v == 5.0) inside.clear();
        else inside.add<Label>("more");
    };
    const basic::Rect r = p.where(s);
    p.send(EventType::pointer_move, r.x + r.w - 10, r.y + r.h * 0.5f);
    p.send(EventType::pointer_down, r.x + r.w - 10, r.y + r.h * 0.5f);
    CHECK(s.value() == 1.0);
    p.frame(0.1);
    CHECK(s.value() == 1.0 && p.ui.next_frame());    // not before the delay
    const ControlId id = s.id();
    for (int i = 0; i < 12; ++i) p.frame(0.1);
    CHECK(!p.ui.tree().get(id) && inside.children().empty() && edits == 1);
    p.send(EventType::pointer_up, 0, 0);
    p.frame();
}

TEST(fields_drag_numbers) {
    Program p;
    std::string heard;
    auto &n = p.column->add<DragNumber>(5.0, 0.0, 100.0, 0.5, 1, [&](double v) { heard += number_text(v, 1) + " "; });
    n.suffix = " m";
    n.on_edit_begin = [&] { heard += "begin "; };
    n.on_edit_end = [&] { heard += "end"; };
    CHECK(n.shown_text() == "5.0 m");
    const basic::Rect r = p.where(n);
    const float x = r.x + 50, y = r.y + r.h * 0.5f;
    p.send(EventType::pointer_move, x, y);
    p.send(EventType::pointer_down, x, y);
    p.send(EventType::pointer_move, x + 10, y);
    CHECK(n.value() == 10.0);
    p.send(EventType::pointer_move, x + 20, y, mod_shift);
    CHECK(n.value() == 60.0);
    p.send(EventType::pointer_move, x + 30, y, mod_alt);
    CHECK(n.value() == 60.5);
    p.send(EventType::pointer_move, x + 900, y);
    p.send(EventType::pointer_up, x + 900, y);
    CHECK(n.value() == 100.0 && !n.typing());
    CHECK(heard == "begin 10.0 60.0 60.5 100.0 end");
    p.frame(1.0);
    p.click(x, y);
    p.frame();
    CHECK(n.typing() && p.ui.router().is_focused(n.control()));
    p.type("42.5");
    p.key(Key::enter);
    CHECK(n.value() == 42.5 && !n.typing());
    p.key(Key::up);
    CHECK(n.value() == 43.0 && !n.editing());
    p.key(Key::enter);
    CHECK(n.typing());
    p.key(Key::escape);
    CHECK(!n.typing());
    p.type("7");
    CHECK(n.typing() && n.value() == 7.0);
}

TEST(fields_vectors_and_angles) {
    Program p;
    std::vector<double> heard;
    auto &v = p.column->add<VectorField>(Vector<double>{1.0, 2.0, 3.0},
                                         [&](const Vector<double> &all) { heard.assign(all.begin(), all.end()); },
                                         VectorOptions{.speed = 1.0});
    double turned = 0.0;
    auto &a = p.column->add<AngleField>(std::numbers::pi / 2.0, [&](double angle) { turned = angle; });
    CHECK(v.fields()[1]->shown_text() == "Y 2.00" && a.shown_text() == "90.0\xC2\xB0");
    const basic::Rect r = p.where(*v.fields()[1]);
    p.send(EventType::pointer_move, r.x + 20, r.y + 5);
    p.send(EventType::pointer_down, r.x + 20, r.y + 5);
    p.send(EventType::pointer_move, r.x + 25, r.y + 5);
    p.send(EventType::pointer_up, r.x + 25, r.y + 5);
    CHECK((heard == std::vector<double>{1.0, 7.0, 3.0}));
    p.focus(a);
    p.key(Key::up);
    CHECK_NEAR(a.angle(), 91.0 * std::numbers::pi / 180.0, 1e-9);
    CHECK_NEAR(turned, a.angle(), 1e-12);
    heard.clear();
    v.set_values({0.0, 0.0, 0.0});
    CHECK(heard.empty() && v.values() == (Vector<double>{0.0, 0.0, 0.0}));
}

TEST(fields_may_end_in_their_own_calls) {
    Program p;
    const auto gone = [&](auto &w, auto &&hear, auto &&act) {
        const ControlId id = w.id();
        const std::string held = "still there";
        std::string seen;
        hear(w, [&w, &seen, held] {
            w.destroy();
            seen = held;
        });
        p.focus(w);
        act(w);
        CHECK(seen == held && !p.ui.tree().get(id));
        p.frame();
    };
    const auto typed = [&](Widget &) { p.type("1"); };
    const auto up = [&](Widget &) { p.key(Key::up); };
    const auto entered = [&](Widget &) { p.key(Key::enter); };
    gone(p.column->add<TextInput>(), [](auto &w, auto f) { w.on_change = [f](const std::string &) { f(); }; }, typed);
    gone(p.column->add<TextInput>(), [](auto &w, auto f) { w.on_edit_begin = f; }, typed);
    gone(p.column->add<TextInput>(), [](auto &w, auto f) { w.on_submit = [f](const std::string &) { f(); }; }, entered);
    gone(p.column->add<NumberField>(), [](auto &w, auto f) { w.on_value = [f](double) { f(); }; }, typed);
    gone(p.column->add<NumberField>(), [](auto &w, auto f) { w.on_value = [f](double) { f(); }; }, up);
    gone(p.column->add<NumberField>(), [](auto &w, auto f) { w.on_edit_begin = f; }, up);
    gone(p.column->add<NumberField>(), [](auto &w, auto f) { w.on_edit_end = f; }, [&](Widget &) {
        p.key(Key::up);
        p.key(Key::enter);
    });
    gone(p.column->add<DragNumber>(), [](auto &w, auto f) { w.on_value = [f](double) { f(); }; }, typed);
    gone(p.column->add<AngleField>(), [](auto &w, auto f) { w.on_angle = [f](double) { f(); }; }, up);
    gone(p.column->add<DragNumber>(), [](auto &w, auto f) { w.on_edit_begin = f; }, [&](Widget &w) {
        const basic::Rect r = p.where(w);
        p.send(EventType::pointer_move, r.x + 2, r.y + 2);
        p.send(EventType::pointer_down, r.x + 2, r.y + 2);
        p.send(EventType::pointer_move, r.x + 40, r.y + 2);
        p.send(EventType::pointer_up, r.x + 40, r.y + 2);
    });
    auto &v = p.column->add<VectorField>(Vector<double>{1.0});
    v.on_change = [&](const Vector<double> &) { v.destroy(); };
    const ControlId id = v.id();
    p.focus(*v.fields()[0]);
    p.key(Key::up);
    CHECK(!p.ui.tree().get(id));
    p.frame();
}

TEST(fields_are_in_forms) {
    Program p;
    register_widget<TextInput>();
    register_widget<NumberField>();
    register_widget<SpinBox>();
    register_widget<DragNumber>();
    register_widget<AngleField>();
    register_widget<VectorField>();
    auto &box = make<VBox>(p.ui);
    auto &plain = box.add<TextInput>("hi");
    plain.placeholder = "Yours";
    plain.input_kind = TextInputKind::email;
    auto &long_one = box.add<TextInput>("one\ntwo");
    long_one.multiline = true;
    long_one.max_length = 40;
    long_one.rows = 6;
    box.add<TextInput>("secret").password = true;
    box.add<NumberField>(1.25, 0.0, 9.0, 0.25, 2);
    box.add<SpinBox>(5.0, 0.0, 10.0);
    auto &drag = box.add<DragNumber>(0.5, 0.0, 1.0, 0.01, 2);
    drag.prefix = "X";
    drag.suffix = "m";
    box.add<AngleField>(0.5);
    box.add<VectorField>(Vector<double>{1.0, 2.0, 3.0});
    box.add<TextInput>();
    box.add<SpinBox>();
    const std::string text = save_form(box);
    CHECK(text.find("secret") == std::string::npos);
    CHECK(text.find("\"cursor\"") == std::string::npos && text.find("\"padding\"") == std::string::npos);
    CHECK(text.find("\"speed\": 0.01") != std::string::npos);

    Form form = load_form(p.ui, text);
    CHECK(form && form.error.empty());
    if (!form) return;
    CHECK(save_form(*form.root) == text);
    const Vector<Widget *> in = form.root->children();
    CHECK(in[0]->as<TextInput>()->text() == "hi" && in[0]->as<TextInput>()->caret() == 2);
    CHECK(in[1]->as<TextInput>()->multiline && in[1]->as<TextInput>()->rows == 6);
    CHECK(in[3]->as<NumberField>()->text() == "1.25" && in[3]->as<NumberField>()->max == 9.0);
    CHECK(in[5]->as<DragNumber>()->shown_text() == "X0.50m");
    CHECK_NEAR(in[6]->as<AngleField>()->angle(), 0.5, 1e-12);
    CHECK(in[7]->as<VectorField>()->values() == (Vector<double>{1.0, 2.0, 3.0}));
    CHECK(load_form(p.ui, R"({"format": "finlet.ui", "version": 1, "root": {"type": "TextInput", "kind": "tel"}})").error ==
          "root.kind: 'tel' is none of text, multiline, number, email, url, password");
}
