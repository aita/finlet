#include <string>

#include "check.hpp"
#include "finlet/control.hpp"
#include "finlet/theme.hpp"

using namespace finlet;

namespace {

struct Pictures : ThemeImages {
    bool find(std::string_view name, TextureId &texture, Vec2 &size) override {
        if (name != "panel.png") return false;
        texture = TextureId::program_texture(7);
        size = vec2(32, 32);
        return true;
    }
};

std::string error_of(std::string_view json) {
    auto styles = make_styles();
    declare_widget_styles(*styles);
    std::string error;
    CHECK(!parse_theme(styles, json, error));
    return error;
}

}  // namespace

TEST(theme_default_ones_are_whole) {
    for (int n = 0; n < 6; ++n) {
        const ThemeKind kind = n % 2 ? ThemeKind::light : ThemeKind::dark;
        auto styles = make_styles();
        ThemeRef theme = default_theme(styles, kind, static_cast<ThemeLook>(n / 2));
        CHECK(theme != nullptr);
        if (!theme) return;
        CHECK(theme->rules().size() > 80);
        // Every variable that a rule names is there, and of the right kind.
        for (const Theme::Rule &rule : theme->rules())
            for (const Theme::Setting &s : rule.settings) {
                if (s.variable.none()) continue;
                const Theme::Variable *v = theme->variable(s.variable);
                CHECK(v && theme->value_of(*v, *styles->value_kind(s.name)));
            }
        // Every rule's type is a widget's.
        for (const Theme::Rule &rule : theme->rules())
            CHECK(rule.selector.type.none() || styles->is_type(rule.selector.type));
    }
}

TEST(theme_from_text) {
    auto styles = make_styles();
    ThemeRef base = default_theme(styles);
    Pictures pictures;
    std::string error;
    ThemeRef theme = parse_theme(styles, R"({
        "format": "finlet.theme", "version": 1,
        "vars": {"accent": "#ff8000", "edge": 3},
        "rules": {
            "Button": {"background": "$accent", "padding": [16, 8], "border_width": "$edge"},
            "Button:hover": {"background": null},
            "Panel": {"background": {"nine_slice": {"image": "panel.png", "insets": [8, 4]}}},
            "Label": {"font": "Meiryo", "text_size": 2e1}
        }})", error, base.get(), &pictures);
    CHECK(theme != nullptr);
    if (!theme) return;
    Tree tree(styles);
    CHECK(tree.set_default_theme(theme));
    Control &b = tree.create();
    b.set_type(styles->find("Button"));
    CHECK_EQ(as<basic::Color>(b.style(style::background).value_or(rgba8(0, 0, 0))).g, 128);
    CHECK_EQ(b.padding().left, 16);
    CHECK_EQ(b.style(style::border_width).value_or(0.0f), 3);
    CHECK_EQ(b.style(style::radius).value_or(0.0f), 5);    // the base's
    CHECK(b.style(style::background, {}, state::hover).get<std::monostate>());
    Control &p = tree.create();
    p.set_type(styles->find("Panel"));
    const NineSlice *n = p.style(style::background).get<NineSlice>();
    CHECK(n && n->texture == TextureId::program_texture(7));
    if (n) CHECK_EQ(n->insets.bottom, 4);
    Control &l = tree.create();
    l.set_type(styles->find("Label"));
    CHECK(l.style(style::font).value_or(FontRef{}).family == styles->find("Meiryo"));
    CHECK_EQ(l.style(style::text_size).value_or(0.0f), 20);
}

TEST(theme_errors_say_where) {
    CHECK(error_of("{\n\"rules\": {\n\"Button\": {\"radius\" 4}}}") == "line 3: ':' expected");
    CHECK(error_of("") == "line 1: a value is missing");
    CHECK(error_of("{} x") == "line 1: text after the end");
    CHECK(error_of("[]") == "theme: an object expected");
    CHECK(error_of(R"({"rule": {}})") == "rule: a theme has no such part");
    CHECK(error_of(R"({"version": 2})") == "theme: a version that this Finlet does not read");
    CHECK(error_of(R"({"rules": {"Button": {"radius": "x"}}})") == "Button radius: \"x\" is no colour");
    CHECK(error_of(R"({"rules": {"Button": {"radius": -1}}})") == "Button radius: not a value of this kind");
    CHECK(error_of(R"({"rules": {"Button": {"radios": 1}}})") == "Button radios: a style value that no widget has");
    CHECK(error_of(R"({"rules": {"Button:over": {"radius": 1}}})") == "Button:over radius: a state that no widget has");
    CHECK(error_of(R"({"rules": {"Panel": {"background": {"nine_slice": {"image": "a.png", "insets": 2}}}}})") ==
          "Panel background: the picture \"a.png\" was not found");
    CHECK(!error_of(std::string(1000, '[')).empty());
    CHECK(!error_of("{\"vars\": {\"a").empty());
    CHECK(!error_of("{\"vars\": {\"a\": 1e999}}").empty());
}

TEST(theme_gradients_and_shadows) {
    std::string error;
    for (const char *text : {R"({"gradient": ["#102030ff", "#40506070"], "from": [0, 0], "to": [1, 0.5], "at": [0.25, 1]})",
                             R"({"color": "#00000060", "offset": [0, 4], "blur": 12, "spread": -2})", "null", "3", "[1, 2]", "[1, 2, 3, 4]", "\"#ff000080\""}) {
        const std::optional<StyleValue> v = parse_style_value(text, error);
        CHECK(v.has_value());
        if (!v) continue;
        const std::optional<StyleValue> again = parse_style_value(style_value_json(*v), error);
        CHECK(again && equal(*again, *v));
    }
    const auto wrong = [&](const char *text) {
        error.clear();
        CHECK(!parse_style_value(text, error));
        return error;
    };
    CHECK(wrong(R"({"gradient": ["#102030"]})") == "a gradient has 2 to 4 colours");
    CHECK(wrong(R"({"gradient": ["#102030", 3]})") == "a colour is wanted, as \"#rrggbb\"");
    CHECK(wrong(R"({"gradient": ["#102030", "#102030"], "at": [1]})") == "\"at\" has a number for each colour");
    CHECK(wrong(R"({"color": "#102030", "blurr": 1})") == "there is no \"blurr\" in it");
    CHECK(wrong(R"({"color": "red"})") == "\"red\" is no colour");
    CHECK(wrong(R"({"offset": [1, 2]})") == "a gradient or a shadow has \"gradient\" or \"color\"");
    CHECK(wrong("[1]") == "2 or 4 numbers expected");
    CHECK(error_of(R"({"rules": {"Button": {"shadow": {"color": "#000000", "blur": -1}}}})") == "Button shadow: not a value of this kind");
    CHECK(error_of(R"({"rules": {"Button": {"background": {"gradient": []}}}})") == "Button background: a gradient has 2 to 4 colours");
    // One that is a variable.
    auto styles = make_styles();
    declare_widget_styles(*styles);
    CHECK(parse_theme(styles, R"({"vars": {"s": {"color": "#000000"}}, "rules": {"Button": {"shadow": "$s"}}})", error));
}
