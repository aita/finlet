#include <optional>
#include <string>
#include <vector>

#include "controls.hpp"
#include "finlet/fields.hpp"
#include "finlet/form.hpp"
#include "finlet/theme.hpp"
#include "finlet/widgets.hpp"
#include "font.hpp"

using namespace controls;

namespace {

/* A Ui with a window, the usual theme and the font of font.hpp. */
struct Program {
    Ui ui;
    Root *root = nullptr;
    double now = 0.0;
    std::vector<std::uint8_t> font = test_font::latin();

    Program() {
        ui.set_window(0, vec2(400, 300), 1);
        ui.tree().set_default_theme(default_theme(ui.tree().styles()));
        ui.fonts().set_default_font(ui.fonts().add(font));
        root = &make<Root>(ui);
        root->show();
    }
    void frame(double by = 0.016) { ui.frame(now += by); }
    void send(EventType type, float x, float y) {
        Event e;
        e.type = type;
        e.pos = {x, y};
        e.time = now;
        if (type != EventType::pointer_move) e.button = PointerButton::left;
        ui.handle(e);
    }
    void press(const Widget &w, float x = 0.5f, float y = 0.5f) {
        const auto r = as<basic::Rect>(w->window_rect());
        send(EventType::pointer_move, r.x + r.w * x, r.y + r.h * y);
        send(EventType::pointer_down, r.x + r.w * x, r.y + r.h * y);
    }
    void release(const Widget &w, float x = 0.5f, float y = 0.5f) {
        const auto r = as<basic::Rect>(w->window_rect());
        send(EventType::pointer_up, r.x + r.w * x, r.y + r.h * y);
    }
    void click(const Widget &w, float x = 0.5f, float y = 0.5f) {
        press(w, x, y);
        release(w, x, y);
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

class Card : public Is<Card, Panel> {
public:
    static constexpr const char *type = "Card";
    explicit Card(Ui &ui) : Is(ui) {}
    ~Card() override { ++ended; }
    void describe(Fields &f) override {
        f.text("title", title);
        f.children(*this);
    }
    std::string title;
    static inline int ended = 0;
};

}  // namespace

TEST(widgets_are_of_their_classes) {
    Program p;
    auto &column = p.root->add<VBox>(FlexOptions{.gap = 4.0f});
    auto &link = column.add<Link>("Home");
    CHECK(column.children().size() == 1 && column.children()[0] == &link);
    CHECK(link.parent() == &column);
    CHECK(link.as<Button>() == &link && link.as<Widget>() == &link && !link.as<Label>());
    CHECK(column.as<Flex>() && !column.as<HBox>());
    CHECK(std::string_view(link.kind()) == "Link");
    CHECK_EQ(static_cast<int>(column->gap()), 4);
}

TEST(widgets_buttons) {
    Program p;
    auto &column = p.root->add<VBox>();
    int pressed = 0;
    std::vector<bool> chosen;
    auto &ok = column.add<Button>("HH", [&] { ++pressed; });
    auto &line = column.add<Selectable>("xx");
    line.on_change = [&](bool on) { chosen.push_back(on); };
    p.frame();
    p.click(ok);
    p.press(ok);
    p.release(line);
    CHECK_EQ(pressed, 1);
    p.key(Key::enter);
    CHECK_EQ(pressed, 2);
    p.click(line);
    p.click(line);
    CHECK((chosen == std::vector<bool>{true, false}));
    const float narrow = static_cast<float>(ok->min_size().x);
    ok.set_text("HHHH");
    p.frame();
    CHECK(static_cast<float>(ok->min_size().x) > narrow);
}

TEST(widgets_may_end_in_their_own_calls) {
    Program p;
    Card::ended = 0;
    auto &card = p.root->add<Card>();
    card->set_anchor(Anchor::full());
    auto &close = card.add<Button>("H");
    const std::string held = "still there";
    std::string seen;
    close.on_press = [&card, &seen, held] {
        card.destroy();
        seen = held;    // (the function, and what it holds, is not gone while it runs)
    };
    const ControlId id = close.id();
    p.frame();
    p.click(close);
    CHECK(seen == held);
    CHECK(!p.ui.tree().get(id));
    CHECK_EQ(Card::ended, 0);
    p.frame();
    CHECK_EQ(Card::ended, 1);

    p.root->add<Card>();
    make<Card>(p.ui);    // (never put anywhere)
    p.root->clear();
    p.frame();
    CHECK_EQ(Card::ended, 2);
    {
        Ui other;
        make<Panel>(other).add<Card>();
    }
    CHECK_EQ(Card::ended, 3);
}

TEST(widgets_choices) {
    Program p;
    auto &column = p.root->add<VBox>();
    auto &box = column.add<Checkbox>("H");
    auto &toggle = column.add<Toggle>("H", true);
    auto group = std::make_shared<RadioGroup>("one");
    auto &one = column.add<RadioButton>("H", group, "one");
    auto &two = column.add<RadioButton>("H", group, "two");
    std::string log;
    box.on_edit_begin = [&] { log += "<"; };
    box.on_change = [&](bool on) { log += on ? "on" : "off"; };
    box.on_edit_end = [&] { log += ">"; };
    group->on_change = [&](const std::string &v) { log += v; };
    box.set_mixed(true);
    p.frame();
    p.click(box);
    CHECK(box.checked() && !box.mixed() && log == "<on>");
    p.click(two);
    p.click(two);
    CHECK(log == "<on>two" && two.checked() && !one.checked());
    CHECK(!p.ui.animating());
    p.click(toggle);
    p.frame();
    CHECK(!toggle.checked() && p.ui.animating());    // the knob moves
    for (int i = 0; i < 30; ++i) p.frame();
    CHECK(!p.ui.animating());
    two.destroy();
    group->set_value("one");
    CHECK(one.checked());
}

TEST(widgets_sliders) {
    Program p;
    auto &column = p.root->add<VBox>();
    column->set_size(vec2(220, 100));
    auto &slider = column.add<Slider>(0.0, 0.0, 10.0, 1.0);
    auto &range = column.add<RangeSlider>(2.0, 8.0, 0.0, 10.0, 1.0);
    std::string log;
    slider.on_edit_begin = [&] { log += "<"; };
    slider.on_change = [&](double v) { log += std::to_string(static_cast<int>(v)); };
    slider.on_edit_end = [&] { log += ">"; };
    p.frame();
    p.press(slider);
    CHECK(log == "<5");
    const auto r = as<basic::Rect>(slider->window_rect());
    p.send(EventType::pointer_move, r.x + r.w, r.y + 2);
    p.release(slider, 1.0f);
    CHECK(log == "<510>");
    p.key(Key::left);
    p.key(Key::home);
    CHECK(log == "<510><9><0>" && slider.value == 0.0);
    p.click(range, 0.99f);
    CHECK(range.high == 10.0 && range.low == 2.0);
    p.click(range, 0.05f);
    CHECK(range.low == 0.0);
    CHECK_NEAR(snapped(0.33, 0.0, 1.0, 0.25), 0.25, 1e-9);
    auto &log_slider = column.add<Slider>(10.0, 1.0, 100.0);
    log_slider.logarithmic = true;
    CHECK_NEAR(log_slider.fraction(), 0.5, 1e-6);
    CHECK_NEAR(log_slider.value_at(0.5), 10.0, 1e-6);
}

TEST(widgets_show_pictures) {
    Program p;
    auto bitmap = std::make_shared<Bitmap>(4, 2);
    auto image = std::make_shared<Image>(p.ui, bitmap);
    auto &picture = p.root->add<Picture>(image);
    p.frame();
    CHECK(is(picture->min_size(), 4, 2));
    const TextureId id = image->texture();
    image.reset();
    CHECK(p.ui.textures().bitmap(id) == bitmap);
    picture.set_image(nullptr);
    CHECK(!p.ui.textures().bitmap(id));
    ImageRef late;
    {
        Ui other;
        late = std::make_shared<Image>(other, bitmap);
    }
    late.reset();    // (after its Ui)
}

constexpr const char *small_form = R"({
  "format": "finlet.ui",
  "version": 1,
  "root": {
    "type": "VBox",
    "gap": 8,
    "children": [
      {
        "type": "Label",
        "text": "Name \"\u3042\"\n",
        "padding": [
          1,
          2,
          3,
          4
        ]
      },
      {
        "type": "Slider",
        "name": "size",
        "value": 0.25,
        "vertical": true,
        "min_width": 30,
        "anchor": "full"
      },
      {
        "type": "RadioButton",
        "text": "One"
      },
      {
        "type": "RadioButton",
        "text": "Two",
        "checked": true
      },
      {
        "type": "RadioButton",
        "group": "group 2",
        "text": "Other"
      },
      {
        "type": "Button",
        "name": "ok",
        "text": "OK",
        "classes": "primary",
        "tooltip": "Saves it",
        "grow": 1,
        "style": {
          "radius": 3,
          "background": "#ff000080"
        }
      }
    ]
  }
}
)";

TEST(forms_are_read_and_written) {
    Program p;
    Form form = load_form(p.ui, small_form);
    CHECK(form && form.error.empty());
    if (!form) return;
    // (A character of a \u is written as itself.)
    std::string same = small_form;
    same.replace(same.find("\\u3042"), 6, "\xE3\x81\x82");
    CHECK(save_form(*form.root) == same);
    CHECK(form.get<Slider>("size") && form.get<Slider>("size")->value == 0.25);
    CHECK(!form.get<Button>("size") && !form.find("nobody"));
    CHECK(form.group("")->value() == "Two");
    CHECK(form.get<Button>("ok")->tooltip == "Saves it");
    p.root->add_child(*form.root);
    p.frame();
    form.find("ok")->destroy();
    CHECK(!form.find("ok"));
}

TEST(forms_say_what_is_wrong) {
    Program p;
    const auto wrong = [&](std::string_view root) {
        const std::size_t before = p.ui.tree().size();
        Form f = load_form(p.ui, R"({"format": "finlet.ui", "version": 1, "root": )" + std::string(root) + "}");
        CHECK(!f && p.ui.tree().size() == before);    // (nothing stays)
        return f.error;
    };
    CHECK(wrong(R"({"type": "VBox", "children": [{"type": "Label"}, {"type": "Label", "text": 3}]})") ==
          "root.children[1].text: a text is wanted");
    CHECK(wrong(R"({"type": "Label", "txt": "a"})") == "root.txt: there is no such field here");
    CHECK(wrong(R"({"type": "Lamp"})") == "root.type: 'Lamp' is no widget that is known here (see `register_widget`)");
    CHECK(wrong(R"({"type": "Label", "align": "up"})") == "root.align: 'up' is none of left, center, right");
    CHECK(wrong(R"({"type": "Label", "grow": -1})") == "root.grow: a control cannot have that");
    CHECK(wrong(R"({"type": "Label", "style": {"radius": "red"}})") ==
          "root.style.radius: a colour is wanted, as \"#rrggbb\" or \"#rrggbbaa\"");
    CHECK(wrong(R"({"type": "VBox", "children": [{"type": "Label", "name": "a"}, {"type": "Label", "name": "a"}]})") ==
          "root.children[1].name: another control is named 'a'");
    CHECK(wrong(R"({"type": "Slider", "logarithmic": true})") == "root.min: a logarithmic slider begins above 0");
    CHECK(wrong(R"({"type": "Picture", "image": {"id": "a", "uri": "b"}})") ==
          "root.image: one of \"id\", \"uri\" and \"base64\" is wanted");
    CHECK(wrong(R"({"type": "Picture", "image": {"uri": "https://a/b.png"}})") ==
          "root.image.uri: only a file's path is read without `read_uri`");
    CHECK(wrong(R"([])") == "file.root: a control is wanted");
    CHECK(load_form(p.ui, "{").error.starts_with("line 1: "));
    CHECK(load_form(p.ui, R"({"format": "finlet.theme"})").error == "file.format: \"finlet.ui\" is wanted");
}

TEST(forms_have_pictures_and_own_widgets) {
    Program p;
    register_widget<Card>();
    auto bitmap = std::make_shared<Bitmap>(2, 1);
    bitmap->set_pixel(0, 0, rgba8(255, 0, 0));
    auto &card = make<Card>(p.ui);
    card.title = "Hero";
    auto named = std::make_shared<Image>(p.ui, bitmap), file = std::make_shared<Image>(p.ui, bitmap),
         pixels = std::make_shared<Image>(p.ui, bitmap, false);
    named->resource = "hero";
    file->uri = "a/hero.png";
    for (const ImageRef &i : {named, file, pixels}) card.add<Picture>(i, Fit::cover);
    const std::string text = save_form(card);
    CHECK(text.find(R"("id": "hero")") != std::string::npos && text.find(R"("uri": "a/hero.png")") != std::string::npos);
    CHECK(text.find(R"("smooth": false)") != std::string::npos);

    std::string asked;
    FormOptions options;
    options.find_image = [&](std::string_view id) { asked += id; return std::make_shared<Image>(TextureId::program_texture(7), vec2(5, 6)); };
    options.read_uri = [&](std::string_view uri, Vector<std::uint8_t> &out) {
        asked += uri;
        out = bitmap->encode_png();
        return true;
    };
    Form form = load_form(p.ui, text, options);
    CHECK(form && asked == "heroa/hero.png");
    if (!form) return;
    CHECK(form.root->as<Card>()->title == "Hero");
    const Vector<Widget *> inside = form.root->children();
    CHECK(inside[0]->as<Picture>()->image()->texture() == TextureId::program_texture(7));
    CHECK(as<basic::Color>(inside[2]->as<Picture>()->image()->bitmap()->pixel(0, 0)).r == 255);
    CHECK(save_form(*form.root) == text);
    CHECK(save_form(card, true).find("\"id\"") == std::string::npos);

    // Without the functions an ID is kept, and a URI is a file.
    CHECK(load_form(p.ui, text).error.find("children[1].image.uri: 'a/hero.png' cannot be read") != std::string::npos);
}

/* One field by its name, as a script has it: the others stay as they are. */
TEST(widgets_one_field) {
    Program p;
    auto &b = p.root->add<Button>("OK");
    CHECK(field(b, "text") == FieldValue(std::string("OK")));
    CHECK(set_field(b, "checked", true));
    CHECK(b.checked());
    CHECK(b.text() == std::string("OK"));

    std::string why;
    CHECK(!set_field(b, "text", 3.0, &why));
    CHECK(why == std::string("Button.text: a text is wanted"));
    CHECK(!set_field(b, "volume", 3.0, &why));
    CHECK(why == std::string("Button.volume: there is no such field here"));
    CHECK(field(b, "volume") == FieldValue());

    auto &s = p.root->add<Slider>(2.0, 0.0, 10.0);
    CHECK(set_field(s, "value", 7.5));
    CHECK_EQ(s.value, 7.5);
    CHECK_EQ(s.max, 10.0);

    auto &l = p.root->add<Label>("text");
    CHECK(set_field(l, "align", std::string("right")));
    CHECK(l.align == TextAlign::end);
    CHECK(!set_field(l, "align", std::string("up")));

    auto &t = p.root->add<TextInput>("abc");
    t.select(1, 2);
    CHECK(set_field(t, "placeholder", std::string("type here")));
    CHECK_EQ(t.caret(), std::size_t{2});
    t.password = true;
    CHECK(set_field(t, "rows", 2.0));
    CHECK(field(t, "text") == FieldValue(std::string("abc")));
    auto &d = p.root->add<DragNumber>(1.25, 0.0, 10.0, 0.5);
    CHECK(set_field(d, "digits", 2.0));
    CHECK(d.text() == std::string("1.25"));
    CHECK(field(d, "step") == FieldValue(0.5));
    CHECK(field(d, "text") == FieldValue(std::string("1.25")));
    auto &angle = p.root->add<AngleField>(1.0);
    CHECK(set_field(angle, "value", 90.0));
    CHECK(angle.angle() > 1.57 && angle.angle() < 1.58);
    CHECK(set_field(angle, "angle", 0.0));
    CHECK_EQ(angle.value(), 0.0);

    // (What a whole file would change: the group, what is inside.)
    auto group = std::make_shared<RadioGroup>("b");
    auto &a = p.root->add<RadioButton>("a", group);
    CHECK(set_field(a, "text", std::string("b")));
    CHECK(a.group() == group);
    CHECK(a.checked());
    auto &scroll = p.root->add<Scroll>();
    scroll.add<Label>("inside");
    CHECK(set_field(scroll, "horizontal", true));
    CHECK_EQ(scroll.children().size(), std::size_t{1});
}

TEST(widgets_a_label_wraps_in_a_box_that_fills_the_window) {
    Program p;
    auto &box = p.root->add<VBox>();
    box->set_anchor(Anchor::full());
    auto &label = box.add<Label>("aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj kkkk llll mmmm nnnn oooo pppp");
    label.set_wrap(true);
    auto &below = box.add<Label>("below");
    p.frame();
    const auto window = as<basic::Rect>(p.root->control().rect());
    const auto r = as<basic::Rect>(label->rect()), next = as<basic::Rect>(below->rect());
    CHECK_EQ(r.w, window.w);
    CHECK(r.h > next.h * 1.5f);
    CHECK(next.y >= r.y + r.h);
}
