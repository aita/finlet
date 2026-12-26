/* Styles: selectors, which rule wins, own and inherited values, variables, states, and
   what is kept between lookups. */
#include <cmath>
#include <initializer_list>
#include <limits>
#include <string>

#include "controls.hpp"
#include "finlet/router.hpp"
#include "finlet/scroll.hpp"
#include "finlet/style.hpp"

using namespace controls;

namespace {

const Color red = rgba8(255, 0, 0), green = rgba8(0, 255, 0), blue = rgba8(0, 0, 255), grey = rgba8(128, 128, 128);

struct Setting {
    const char *selector;
    const char *name;
    StyleValue value;
};

struct Styled : Fixture {
    Styles &styles = *tree.styles();
    StyleName control = styles.declare_type("Control");
    StyleName button = styles.declare_type("Button", control);
    StyleName fancy = styles.declare_type("Fancy", button);
    StyleName panel = styles.declare_type("Panel", control);
    StyleName label = styles.declare_type("Label", control);

    ThemeRef theme(std::initializer_list<Setting> rules, const ThemeRef &base = nullptr) {
        ThemeBuilder b(tree.styles());
        if (base) CHECK(b.extend(*base));
        for (const Setting &s : rules) CHECK(b.set(s.selector, s.name, s.value) == StyleError::none);
        return b.build();
    }
    Control &add(StyleName type, Control *parent = nullptr, LayoutKind kind = LayoutKind::place) {
        Control &c = make(kind, parent);
        CHECK(c.set_type(type));
        return c;
    }
};

bool is(const StyleResult &r, const StyleValue &want) { return r && equal(*r.value, want); }
bool is(Edges e, float l, float t, float r, float b) {
    return e.left == l && e.top == t && e.right == r && e.bottom == b;
}
std::string text(const Vector<char> &v) { return {v.begin(), v.end()}; }

}  // namespace

// ---- names and selectors ----

TEST(style_names_are_interned) {
    Styles s;
    CHECK(s.text(style::background) == "background" && s.text(style::focus_ring) == "focus_ring");
    CHECK(s.text(style::bar_gap) == "bar_gap" && s.text(style::font) == "font");
    CHECK(s.state(s.find("focus_visible")) == state::focus_visible && s.state(s.find("disabled")) == state::disabled);
    CHECK(s.name("").none() && s.find("new").none() && s.text({}).empty() && s.text({9999}).empty());
    const StyleName a = s.name("new");
    CHECK(!a.none() && s.name("new") == a && s.find("new") == a && s.text(a) == "new");
    const std::string_view kept = s.text(a);
    for (int i = 0; i < 100; ++i) s.name("n" + std::to_string(i));
    CHECK(kept == "new" && s.text(s.find("n42")) == "n42");
}

TEST(style_declarations_agree) {
    Styles s;
    const StyleName needle = s.declare_value("needle", StyleKind::color);
    CHECK(!needle.none() && s.declare_value("needle", StyleKind::color) == needle);
    CHECK(s.declare_value("needle", StyleKind::length).none());
    CHECK(s.declare_value("9lives", StyleKind::length).none() && s.declare_part("a b").none());
    CHECK(!s.affects_layout(needle) && s.affects_layout(style::padding) && !s.affects_layout(style::radius));
    const StyleName base = s.declare_type("Base"), more = s.declare_type("More", base);
    CHECK(!more.none() && s.base(more) == base && s.declare_type("More", base) == more);
    CHECK(s.declare_type("More").none() && s.declare_type("x-y").none() && s.declare_type("X", needle).none());
    CHECK(s.declare_type("Self", s.name("Self")).none());
    // One bit a state: 64 in all.
    const StateMask checked = s.declare_state("checked");
    CHECK(checked == 32 && s.declare_state("checked") == checked && s.state_name(checked) == s.find("checked"));
    for (int i = 6; i < 64; ++i) CHECK(s.declare_state("s" + std::to_string(i)) != 0);
    CHECK(s.declare_state("one-too-many") == 0);
    CHECK(s.state_name(3).none() && s.state_name(0).none());
}

TEST(style_selectors_parse) {
    Styles s;
    s.declare_part("knob");
    Selector x;
    CHECK(s.parse(" Button.primary.big:hover::focus_ring ", x) == StyleError::none);
    CHECK(x.type == s.find("Button") && x.classes.size() == 2 && x.states == state::hover);
    CHECK(x.part == style::focus_ring);
    CHECK(text(s.selector_text(x)) == "Button.primary.big:hover::focus_ring");
    CHECK(s.parse("*", x) == StyleError::none && x == Selector{} && text(s.selector_text(x)) == "*");
    CHECK(s.parse(".danger", x) == StyleError::none && x.type.none() && x.classes.size() == 1);
    CHECK(s.parse("Slider::knob:hover:focus", x) == StyleError::none);   // states after the part
    CHECK(x.states == (state::hover | state::focus) && text(s.selector_text(x)) == "Slider:hover:focus::knob");
    Selector y;
    CHECK(s.parse("A.b.a.b", x) == StyleError::none && s.parse("A.a.b", y) == StyleError::none && x == y);
    for (const char *bad : {"", "  ", "Button >Label", "Button:", "9Button", "Bu-tton", "A..b", "A:::hover", "**", "A.b c"})
        CHECK(s.parse(bad, x) == StyleError::bad_selector);
    CHECK(s.parse("Button:shiny", x) == StyleError::unknown_state);
    CHECK(s.parse("Button::nose", x) == StyleError::unknown_part);
    CHECK(s.parse("Slider::knob::knob", x) == StyleError::two_parts);
    CHECK(x == y);   // (nothing stored)
}

TEST(style_values_are_checked) {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::nanf("");
    const auto good = [](StyleKind k, const StyleValue &v) { return Styles::checked(k, v).has_value(); };
    CHECK(good(StyleKind::number, -3.0f) && !good(StyleKind::number, inf) && !good(StyleKind::number, red));
    CHECK(good(StyleKind::length, 0.0f) && !good(StyleKind::length, -1.0f) && !good(StyleKind::length, nan));
    CHECK(good(StyleKind::pair, vec2(-1, 2)) && !good(StyleKind::pair, 1.0f) && !good(StyleKind::pair, vec2(nan, 0)));
    CHECK(equal(*Styles::checked(StyleKind::sides, 3.0f), edges(3, 3, 3, 3)));
    CHECK(equal(*Styles::checked(StyleKind::sides, vec2(1, 2)), edges(1, 2, 1, 2)));
    CHECK(good(StyleKind::sides, edges(1, 2, 3, 4)) && !good(StyleKind::sides, edges(1, -2, 3, 4)));
    CHECK(!good(StyleKind::sides, red));
    CHECK(good(StyleKind::color, red) && !good(StyleKind::color, {}) && !good(StyleKind::color, 1.0f));
    CHECK(good(StyleKind::background, red) && good(StyleKind::background, {}) && !good(StyleKind::background, 1.0f));
    NineSlice n{TextureId::program_texture(7), vec2(4, 4), edges(2, 2, 2, 2)};
    CHECK(good(StyleKind::background, n) && !good(StyleKind::color, n));   // the borders may meet
    n.insets = edges(10, 0, 0, 0);
    CHECK(!good(StyleKind::background, n));
    CHECK(good(StyleKind::font, FontRef{}) && !good(StyleKind::font, 1.0f));
}

// ---- themes ----

TEST(style_theme_builder_refuses_and_changes_nothing) {
    const StylesRef styles = make_styles();
    ThemeBuilder b(styles);
    CHECK(b.set("Button", "radios", 4.0f) == StyleError::unknown_value);
    CHECK(b.set("Button", "radius", -1.0f) == StyleError::bad_value);
    CHECK(b.set("Button", "background", 4.0f) == StyleError::bad_value);
    CHECK(b.set("Button:shiny", "radius", 1.0f) == StyleError::unknown_state);
    CHECK(b.set_variable("Button", "radius", "a b") == StyleError::bad_name);
    CHECK(b.variable("1", 1.0f) == StyleError::bad_name);
    CHECK(b.build()->rules().empty() && b.build()->variables().empty());
    CHECK(!b.extend(*ThemeBuilder(make_styles()).build()));   // names of another table
}

TEST(style_a_theme_extends_another) {
    const StylesRef styles = make_styles();
    ThemeBuilder first(styles);
    first.set("Button", "radius", 2.0f);
    first.set("Button", "background", red);
    first.variable("a", red);
    const ThemeRef base = first.build();
    ThemeBuilder b(styles);
    CHECK(b.extend(*base));
    b.set(" Button ", "background", green);   // the same selector
    b.set_variable("Panel", "radius", "b");
    b.variable("b", 3.0f);
    const ThemeRef more = b.build();
    CHECK_EQ(more->rules().size(), 2);
    const auto &r = more->rules()[0].settings;
    CHECK(r.size() == 2 && equal(r[0].value, 2.0f) && equal(r[1].value, green));
    CHECK(more->rules()[1].settings[0].variable == styles->find("b"));
    CHECK_EQ(more->variables().size(), 2);
    CHECK(equal(base->rules()[0].settings[1].value, red));   // the base stays as it was
}

TEST(style_states_then_classes_then_type_then_order) {
    Styled f;
    Control &root = f.add(f.control);
    CHECK(root.set_theme(f.theme({{"Button:hover", "background", red},
                                  {"*.primary", "background", green},
                                  {"Fancy", "background", blue},
                                  {"Button", "background", grey},
                                  {"*", "background", rgba8(1, 1, 1)}})));
    Control &c = f.add(f.fancy, &root), &plain = f.add(f.button, &root), &panel = f.add(f.panel, &root);
    CHECK(c.set_classes("primary"));
    CHECK(is(c.style(style::background, {}, state::hover), red));   // a state beats all
    CHECK(is(c.style(style::background), green));                   // then a class
    CHECK(c.set_classes(""));
    CHECK(is(c.style(style::background), blue));       // the exact type
    CHECK(is(plain.style(style::background), grey));   // ... or the closest it is based on
    CHECK(is(panel.style(style::background), rgba8(1, 1, 1)));
    root.set_theme(f.theme({{"Button.a", "radius", 1.0f}, {"Button.b", "radius", 2.0f}}));
    plain.set_classes("b a");
    CHECK(is(plain.style(style::radius), 2.0f));   // equal: the later rule
    root.set_theme(f.theme({{"Button:hover", "radius", 1.0f}, {"*:hover:focus", "radius", 2.0f}}));
    CHECK(is(plain.style(style::radius, {}, state::hover | state::focus), 2.0f));
    CHECK(is(plain.style(style::radius, {}, state::hover), 1.0f));
    CHECK(plain.style(style::radius).status == StyleStatus::missing);
}

TEST(style_an_inner_theme_hides_an_outer_one_value_by_value) {
    Styled f;
    Control &outer = f.add(f.control), &inner = f.add(f.control, &outer), &b = f.add(f.button, &inner);
    outer.set_theme(f.theme({{"Button:hover", "background", red}, {"Button:hover", "radius", 9.0f}}));
    inner.set_theme(f.theme({{"Button", "background", green}}));
    CHECK(is(b.style(style::background, {}, state::hover), green));
    CHECK(is(b.style(style::radius, {}, state::hover), 9.0f));
    CHECK(f.tree.set_default_theme(f.theme({{"*", "radius", 1.0f}, {"*", "background", blue}})));
    CHECK(is(b.style(style::radius), 1.0f) && is(b.style(style::background), green));
    CHECK(f.tree.set_default_theme(nullptr));
    CHECK(!b.style(style::radius));
}

TEST(style_parts) {
    Styled f;
    const StyleName knob = f.styles.declare_part("knob");
    const StyleName ease = f.styles.declare_value("ease", StyleKind::number);
    Control &c = f.add(f.button);
    c.set_theme(f.theme({{"Button::knob", "background", red},
                         {"Button::knob:hover", "background", green},
                         {"Button", "ease", 0.5f},
                         {"Button", "text_size", 30.0f}}));
    CHECK(is(c.style(style::background, knob), red) && is(c.style(style::background, knob, state::hover), green));
    CHECK(!c.style(style::background) && !c.style(style::background, style::focus_ring));
    CHECK(is(c.style(ease), 0.5f) && !c.style(ease, knob));
    CHECK(!c.style(style::text_size, knob) && !c.style(style::padding, knob));   // a part inherits nothing
    c.set_style(style::background, blue);
    CHECK(is(c.style(style::background, knob), red));   // the own value is the control's
}

// ---- own and inherited values ----

TEST(style_own_values_win_and_are_given_back) {
    Styled f;
    Control &root = f.add(f.control), &c = f.add(f.panel, &root);
    root.set_theme(f.theme({{"Panel", "radius", 3.0f}}));
    CHECK(is(c.style(style::radius), 3.0f) && c.own_style(style::radius) == nullptr);
    CHECK(c.set_style(style::radius, 7.0f));
    CHECK(is(c.style(style::radius), 7.0f) && equal(*c.own_style(style::radius), 7.0f));
    CHECK(!c.set_style(style::radius, -1.0f) && !c.set_style(style::radius, red));
    CHECK(is(c.style(style::radius), 7.0f));
    c.clear_style(style::radius);
    CHECK(is(c.style(style::radius), 3.0f));
    CHECK(c.set_style(style::padding, 5.0f) && is(c.padding(), 5, 5, 5, 5));
    c.clear_style(style::padding);
    c.clear_style(style::padding);   // (nothing the second time)
    CHECK(is(c.padding(), 0, 0, 0, 0));
    const StyleName other = f.styles.name("no_such_value");
    CHECK(c.style(other).status == StyleStatus::missing && !c.set_style(other, 1.0f));
}

TEST(style_text_values_come_from_the_parent) {
    Styled f;
    Control &root = f.add(f.control), &box = f.add(f.panel, &root), &c = f.add(f.label, &box);
    CHECK(is(c.style(style::text_size), 16.0f) && is(c.style(style::text_color), rgba8(255, 255, 255)));
    CHECK(is(c.style(style::font), FontRef{}));
    root.set_style(style::text_size, 22.0f);
    root.set_style(style::text_color, red);
    CHECK(is(c.style(style::text_size), 22.0f) && is(c.style(style::text_color), red));
    box.set_theme(f.theme({{"Label", "text_color", green}}));
    CHECK(is(c.style(style::text_color), green) && is(c.style(style::text_size), 22.0f));
    box.set_theme(nullptr);
    CHECK(is(c.style(style::text_color), red));
    root.set_gap(9);
    CHECK(c.gap() == 0.0f && root.gap() == 9.0f);   // only the text values
}

TEST(style_an_inherited_value_follows_the_parents_states) {
    Styled f;
    Control &root = f.add(f.control), &box = f.add(f.panel, &root), &c = f.add(f.label, &box);
    root.set_theme(f.theme({{"Panel:disabled", "text_color", red}}));
    CHECK(is(c.style(style::text_color), rgba8(255, 255, 255)));
    box.set_disabled(true);
    CHECK(is(c.style(style::text_color), red));
    CHECK(is(c.style(style::text_color, {}, state::hover), red));   // (the states given are the label's)
    box.set_disabled(false);
    CHECK(is(c.style(style::text_color), rgba8(255, 255, 255)));
}

TEST(style_variables_come_from_the_rules_theme_then_outwards) {
    Styled f;
    const auto theme = [&](const char *selector, const char *name, const char *uses, const char *var, StyleValue v) {
        ThemeBuilder b(f.tree.styles());
        if (uses) CHECK(b.set_variable(selector, name, uses) == StyleError::none);
        if (var) CHECK(b.variable(var, v) == StyleError::none);
        return b.build();
    };
    Control &outer = f.add(f.control), &inner = f.add(f.control, &outer), &b = f.add(f.button, &inner);
    outer.set_theme(theme("Button", "background", "accent", "accent", red));
    inner.set_theme(theme("", "", nullptr, "accent", green));
    CHECK(is(b.style(style::background), red));   // not an inner theme's
    inner.set_theme(theme("Button", "background", "accent", nullptr, {}));
    CHECK(is(b.style(style::background), red));   // from outside the rule's own
    outer.set_theme(nullptr);
    StyleResult r = b.style(style::background);
    CHECK(!r && r.status == StyleStatus::no_variable && r.variable == f.styles.find("accent"));
    f.tree.set_default_theme(theme("", "", nullptr, "accent", blue));
    CHECK(is(b.style(style::background), blue));
    inner.set_theme(theme("Button", "padding", "room", "room", vec2(1, 2)));
    CHECK(is(b.padding(), 1, 2, 1, 2));           // made into the rule's kind
    inner.set_theme(theme("Button", "padding", "room", "room", red));
    r = b.style(style::padding);
    CHECK(!r && r.status == StyleStatus::bad_variable);
    CHECK(is(b.padding(), 0, 0, 0, 0));           // the layout goes on with none
}

TEST(style_types_classes_and_themes_are_checked) {
    Styled f;
    Control &c = f.add(f.button);
    CHECK(!c.set_type(f.styles.name("Undeclared")) && c.type() == f.button);
    CHECK(c.set_classes(" a  b a\t") && c.classes().size() == 2 && f.styles.text(c.classes()[1]) == "b");
    CHECK(!c.set_classes("bad!") && c.classes().size() == 2);
    const StyleName none[] = {StyleName{}};
    CHECK(!c.set_classes(none));
    CHECK(c.set_classes("x-y _z") && c.classes().size() == 2);
    const ThemeRef foreign = ThemeBuilder(make_styles()).build();
    CHECK(!c.set_theme(foreign) && !c.theme() && !f.tree.set_default_theme(foreign));
    const StateMask checked = f.styles.declare_state("checked");
    CHECK(!c.set_state(state::hover, true) && !c.set_state(checked | state::disabled, true) && c.states() == 0);
    CHECK(c.set_state(checked, true) && c.states() == checked);
    c.set_theme(f.theme({{"Button:checked", "radius", 4.0f}}));
    CHECK(is(c.style(style::radius), 4.0f));
    c.set_state(checked, false);
    CHECK(!c.style(style::radius) && c.states() == 0);
}

TEST(style_trees_share_names_and_themes) {
    const StylesRef styles = make_styles();
    Tree a(styles), b(styles);
    ThemeBuilder t(styles);
    t.set("*", "gap", 3.0f);
    const ThemeRef theme = t.build();
    Control &x = a.create(), &y = b.create();
    CHECK(x.set_theme(theme) && y.set_theme(theme) && x.gap() == 3.0f && y.gap() == 3.0f);
}

// ---- what is kept ----

TEST(style_lookups_follow_moves_and_changes) {
    Styled f;
    Control &plain = f.add(f.panel), &big = f.add(f.panel), &c = f.add(f.label, &plain);
    big.set_theme(f.theme({{"*", "text_size", 30.0f}, {"Label.tiny", "text_size", 8.0f}}));
    const auto size = [&] { return c.style(style::text_size).value_or(0.0f); };
    CHECK(size() == 16.0f);
    f.tree.add_child(big, c);
    CHECK(size() == 30.0f);
    c.set_classes("tiny");
    CHECK(size() == 8.0f);
    c.set_style(style::text_size, 12.0f);
    CHECK(size() == 12.0f);
    c.clear_style(style::text_size);
    CHECK(size() == 8.0f);
    c.set_classes("");
    CHECK(size() == 30.0f);
    f.tree.detach(c);
    CHECK(size() == 16.0f);
    plain.set_style(style::text_size, 20.0f);
    f.tree.add_child(plain, c);
    CHECK(size() == 20.0f);
    plain.set_theme(f.theme({{"Button", "text_size", 5.0f}}));
    CHECK(size() == 20.0f);
    c.set_type(f.button);
    CHECK(size() == 5.0f);
}

TEST(style_kept_values_agree_with_fresh_ones_in_every_state) {
    // Every set of states, twice and in an order that mixes them, against the themes asked anew.
    Styled f;
    const std::initializer_list<Setting> outer = {{"Button:hover", "radius", 1.0f}, {"Button", "radius", 2.0f},
                                                  {"*:focus:held", "radius", 3.0f}, {"*", "text_size", 4.0f}};
    const std::initializer_list<Setting> inner = {{"Button.a:disabled", "radius", 5.0f}, {"Button:held", "radius", 6.0f},
                                                  {"Panel:hover", "text_size", 7.0f}};
    const ThemeRef o = f.theme(outer), i = f.theme(inner);
    Control &root = f.add(f.control), &panel = f.add(f.panel, &root), &kept = f.add(f.button, &panel);
    root.set_theme(o);
    panel.set_theme(i);
    kept.set_classes("a");
    for (std::uint32_t round = 0; round < 64; ++round) {
        const StateMask s = (round * 13) % 32;
        const Theme::Setting *want = nullptr;
        for (const ThemeRef &t : {i, o}) {
            StateMask relevant = 0;
            if (!want) want = t->match(kept.type(), kept.classes(), s, {}, style::radius, relevant);
        }
        CHECK(want && is(kept.style(style::radius, {}, s), want->value));
    }
}

// ---- the layout ----

TEST(style_box_values_reach_the_layout) {
    Styled f;
    Control &root = f.add(f.panel, nullptr, LayoutKind::flex);
    Control &a = f.fixed(&root, 10, 10), &b = f.fixed(&root, 10, 10);
    f.layout(root);
    CHECK(is(root.rect(), 0, 0, 20, 10));
    CHECK(!f.tree.needs_layout(root, vec2(400, 300)));
    root.set_theme(f.theme({{"Panel", "padding", vec2(3, 4)}, {"Panel", "gap", 5.0f}, {".wide", "margin", 1.0f}}));
    f.layout(root);
    CHECK(is(root.rect(), 0, 0, 31, 18) && is(a.rect(), 3, 4, 10, 10) && is(b.rect(), 18, 4, 10, 10));
    b.set_classes("wide");
    f.layout(root);
    CHECK(is(root.rect(), 0, 0, 33, 20) && is(b.rect(), 19, 5, 10, 10));
    root.set_padding(edges(0, 0, 0, 0));   // its own wins
    f.layout(root);
    CHECK(is(a.rect(), 0, 0, 10, 12));
    root.clear_style(style::padding);
    f.layout(root);
    CHECK(is(a.rect(), 3, 4, 10, 12));
}

TEST(style_only_what_moves_things_lays_out_again) {
    Styled f;
    Control &root = f.add(f.panel), &c = f.add(f.button, &root);
    const auto dirty = [&] { return f.tree.needs_layout(root, vec2(400, 300)); };
    root.set_theme(f.theme({{"Button:hover", "background", red}, {"Button:held", "padding", 5.0f}}));
    f.layout(root);
    c.set_style(style::background, blue);
    c.set_style(style::radius, 3.0f);
    c.set_style(style::text_color, red);
    CHECK(!dirty());
    c.set_style(style::text_size, 16.0f);   // what it was
    CHECK(!dirty());
    c.set_style(style::text_size, 20.0f);
    CHECK(dirty());
    f.layout(root);
    c.set_disabled(true);                   // no rule for it
    c.set_disabled(false);
    CHECK(!dirty());
    const StateMask on = f.styles.declare_state("on");
    root.set_theme(f.theme({{"Button:on", "padding", 5.0f}, {"Button:disabled", "background", red}}));
    f.layout(root);
    c.set_disabled(true);
    CHECK(!dirty());
    c.set_state(on, true);
    CHECK(dirty());
    f.layout(root);
    CHECK(is(c.padding(), 5, 5, 5, 5));
}

TEST(style_a_theme_set_while_arranging_counts_at_once) {
    struct Arranger : ControlDelegate {
        ThemeRef theme;
        void arrange(Control &c, Rect) override {
            Control &box = *c.children()[0];
            box.min_size();                 // measured with no padding
            box.set_theme(theme);
            const Vec2 m = box.min_size();
            c.tree().place(box, rect(0, 0, static_cast<float>(m.x), static_cast<float>(m.y)));
        }
    } arranger;
    Styled f;
    arranger.theme = f.theme({{"Button", "padding", 5.0f}});
    Control &root = f.tree.create(LayoutKind::custom, &arranger);
    Control &box = f.add(f.panel, &root, LayoutKind::flex), &b = f.add(f.button, &box);
    f.layout(root);
    CHECK(is(box.rect(), 0, 0, 10, 10) && is(b.rect(), 0, 0, 10, 10));
    CHECK(!f.tree.needs_layout(root, vec2(400, 300)));
    CHECK(f.tree.destroy(root));
}

TEST(style_a_scroll_takes_its_gutter_and_bars) {
    Styled f;
    ScrollDelegate scrolls;
    Control &root = f.tree.create(LayoutKind::scroll, &scrolls);
    CHECK(root.gutter() == 0.0f && scrolls.style(root).bar_width == ScrollStyle{}.bar_width);
    root.set_theme(f.theme({{"*", "bar_width", 5.0f}, {"*", "bar_gap", 6.0f}}));
    CHECK(root.gutter() == 11.0f && scrolls.style(root).bar_width == 5.0f);
    CHECK(root.set_gutter(3.0f) && root.gutter() == 3.0f && !root.set_gutter(-1.0f));
    root.clear_gutter();
    CHECK(root.gutter() == 11.0f);
    CHECK(f.tree.destroy(root));
}

// ---- roots opened for a control ----

TEST(style_a_popup_is_styled_as_its_opener) {
    Styled f;
    Control &root = f.add(f.control), &opener = f.add(f.button, &root), &popup = f.add(f.panel);
    root.set_theme(f.theme({{"Panel", "padding", 4.0f}}));
    opener.set_style(style::text_size, 30.0f);
    f.layout(popup);
    CHECK(popup.set_style_parent(opener.id()) && popup.style_parent() == opener.id());
    CHECK(is(popup.padding(), 4, 4, 4, 4) && is(popup.style(style::text_size), 30.0f));
    f.layout(popup);
    CHECK(!f.tree.needs_layout(popup, vec2(400, 300)));
    opener.set_style(style::text_size, 40.0f);   // in another root
    CHECK(f.tree.needs_layout(popup, vec2(400, 300)));
    f.layout(popup);
    CHECK(f.tree.destroy(root));                 // its theme goes with it
    CHECK(is(popup.padding(), 0, 0, 0, 0) && is(popup.style(style::text_size), 16.0f));
    CHECK(f.tree.needs_layout(popup, vec2(400, 300)));
}

TEST(style_parents_make_no_loop) {
    Styled f;
    Control &a = f.add(f.panel), &in_a = f.add(f.panel, &a), &b = f.add(f.panel), &in_b = f.add(f.panel, &b);
    CHECK(!a.set_style_parent(in_a.id()) && !a.set_style_parent(a.id()));
    CHECK(a.set_style_parent(in_b.id()));
    CHECK(!b.set_style_parent(in_a.id()) && b.style_parent().none());
    CHECK(f.tree.add_child(in_a, b));            // now a is styled as something inside it
    CHECK(a.style_parent().none());
    CHECK(is(in_b.style(style::text_size), 16.0f));
    // A control's link counts once it is a root again.
    CHECK(in_b.set_style_parent(a.id()) && f.tree.detach(in_b) && in_b.style_parent() == a.id());
}

// ---- the router ----

TEST(style_states_follow_the_router) {
    Styled f;
    f.tree.set_default_theme(f.theme({{"Button:hover", "padding", 5.0f}}));
    Control &root = f.make(LayoutKind::place, nullptr, rect(0, 0, 200, 200));
    Control &a = f.make(LayoutKind::place, &root, rect(0, 0, 50, 50)), &b = f.make(LayoutKind::place, &root, rect(100, 0, 50, 50));
    a.set_type(f.button);
    a.set_focusable(true);
    b.set_focusable(true);
    {
        Router router(f.tree);
        router.set_window_size(0, vec2(400, 300));
        CHECK(router.add_root(root));
        const auto pointer = [&](EventType t, float x) {
            Event e;
            e.type = t;
            e.pos = {x, 10};
            if (t != EventType::pointer_move) e.button = PointerButton::left;
            router.handle(e);
        };
        const auto tab = [&] {
            Event e;
            e.type = EventType::key_down;
            e.key = Key::tab;
            router.handle(e);
            e.type = EventType::key_up;
            router.handle(e);
        };
        router.update(0);
        pointer(EventType::pointer_move, 10);
        CHECK(a.states() == state::hover && root.states() == 0);
        router.update(0);
        CHECK(is(a.padding(), 5, 5, 5, 5) && !f.tree.needs_layout(root, vec2(400, 300)));
        pointer(EventType::pointer_down, 10);
        CHECK(a.states() == (state::hover | state::held | state::focus));
        pointer(EventType::pointer_move, 110);
        CHECK(a.states() == (state::held | state::focus) && b.states() == state::hover);
        a.set_disabled(true);
        CHECK(a.states() == (state::focus | state::disabled));
        a.set_disabled(false);
        pointer(EventType::pointer_up, 110);
        CHECK(a.states() == state::focus);
        tab();
        CHECK(a.states() == 0 && b.states() == (state::hover | state::focus | state::focus_visible));
        pointer(EventType::pointer_down, 110);   // a press: no ring any more
        CHECK(b.states() == (state::hover | state::held | state::focus));
        router.release(b);
        CHECK(b.states() == (state::hover | state::focus));
        b.set_visible(false);
        router.update(0);
        CHECK(b.states() == 0);
        tab();
        CHECK(a.states() == (state::focus | state::focus_visible));
    }
    CHECK(a.states() == 0);   // no router, no states
}

TEST(style_a_handler_sees_the_states_of_its_event) {
    struct Watch : ControlDelegate {
        StateMask down = 0, up = 0, blur = 0;
        bool event(Control &c, const ControlEvent &e) override {
            if (e.kind == ControlEventKind::down) down = c.states();
            if (e.kind == ControlEventKind::up) up = c.states();
            if (e.kind == ControlEventKind::blur) blur = c.states() | 256;
            return false;
        }
    } watch;
    Tree tree;
    Router router(tree);
    router.set_window_size(0, vec2(100, 100));
    Control &c = tree.create(LayoutKind::place, &watch);
    c.set_size(vec2(50, 50));
    c.set_focusable(true);
    CHECK(router.add_root(c));
    Event e;
    e.button = PointerButton::left;
    e.pos = {5, 5};
    e.type = EventType::pointer_down;
    router.handle(e);
    e.type = EventType::pointer_up;
    router.handle(e);
    router.clear_focus();
    CHECK(watch.down == (state::hover | state::held | state::focus));
    CHECK(watch.up == (state::hover | state::focus) && watch.blur == (state::hover | 256));
}

TEST(style_gradients_and_shadows) {
    Tree tree;
    Control &c = tree.create();
    const Color two[] = {rgba8(1, 2, 3), rgba8(4, 5, 6)}, five[5] = {};
    const Gradient g = gradient(two);
    CHECK(g.count == 2 && g.at[0] == 0.0f && g.at[1] == 1.0f && gradient(five).count == Gradient::most);
    CHECK(c.set_style(style::background, g));
    CHECK(equal(*c.style(style::background).value, StyleValue(g)));
    CHECK(!equal(StyleValue(gradient(two, vec2(0, 0), vec2(1, 0))), StyleValue(g)));
    CHECK(!c.set_style(style::background, gradient({two, 1})));                        // one colour
    CHECK(!c.set_style(style::background, gradient(two, vec2(1, 1), vec2(1, 1))));    // no way to go
    const float back[] = {1.0f, 0.5f};
    CHECK(!c.set_style(style::background, gradient(two, vec2(0, 0), vec2(0, 1), back)));
    CHECK(!c.set_style(style::border_color, g) && !c.set_style(style::background, Shadow{}));
    CHECK(c.set_style(style::shadow, Shadow{}) && c.set_style(style::shadow, std::monostate{}));
    CHECK(!c.set_style(style::shadow, Shadow{vec2(0, 0), -1.0f}) && !c.set_style(style::shadow, two[0]));
}
