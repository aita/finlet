#include <string>

#include "controls.hpp"
#include "finlet/inspect.hpp"

using namespace controls;

namespace {

struct Inspected : Fixture {
    Router router{tree};
    Styles &styles = *tree.styles();
    StyleName panel = styles.declare_type("Panel"), button = styles.declare_type("Button");
    Control &root = make(LayoutKind::place);
    Control &box = make(LayoutKind::place, &root);
    Control &label = make(LayoutKind::place, &box);

    Inspected() {
        root.set_size(vec2(200, 100));
        box.set_type(panel);
        box.set_position(vec2(10, 10));
        box.set_size(vec2(100, 50));
        label.set_type(button);
        label.set_position(vec2(80, 10));
        label.set_size(vec2(40, 20));    // (partly outside the box)
        label.set_takes_pointer(false);
        router.add_root(root);
        CHECK(tree.layout(root, vec2(200, 100)));
    }
};

}  // namespace

TEST(inspect_finds_what_is_seen) {
    Inspected f;
    const auto at = [&](float x, float y, int below = 100) { return control_at(f.router, 0, vec2(x, y), below); };
    CHECK(at(95, 25) == &f.label);    // though pointers go through it
    CHECK(at(20, 20) == &f.box && at(5, 5) == &f.root && !at(300, 5));
    CHECK(at(115, 25) == &f.label);
    f.box.set_clips(true);
    CHECK(at(115, 25) == &f.root);
    f.label.set_visible(false);
    CHECK(at(95, 25) == &f.box);
    f.label.set_visible(true);

    // An empty layer over it is not seen; an inspector leaves itself out.
    Control &layer = f.make(LayoutKind::place);
    layer.set_size(vec2(200, 100));
    layer.set_z(50);
    f.router.add_root(layer);
    CHECK(f.tree.layout(layer, vec2(200, 100)));
    CHECK(at(95, 25) == &layer && at(95, 25, 50) == &f.label);
    layer.set_takes_pointer(false);
    CHECK(at(95, 25) == &f.label);
}

TEST(inspect_tells_where_styles_come_from) {
    Inspected f;
    CHECK(style_text(f.label).empty());
    CHECK(selector_of(f.root) == "*" && selector_of(f.label) == "Button");

    ThemeBuilder outer(f.tree.styles()), inner(f.tree.styles());
    CHECK(outer.variable("accent", rgba8(1, 2, 255)) == StyleError::none);
    CHECK(outer.set_variable("Button:hover", "background", "accent") == StyleError::none);
    CHECK(outer.set("Button", "background", rgba8(9, 9, 9, 128)) == StyleError::none);
    CHECK(outer.set("Panel", "text_size", 12.5f) == StyleError::none);
    CHECK(outer.set("Button::focus_ring", "border_width", 2.0f) == StyleError::none);
    CHECK(outer.set("Panel", "gap", 3.0f) == StyleError::none);
    CHECK(inner.set(".big", "padding", edges(1, 2, 3, 4)) == StyleError::none);
    CHECK(inner.set_variable("Button", "radius", "nowhere") == StyleError::none);
    CHECK(f.tree.set_default_theme(outer.build()));
    CHECK(f.box.set_theme(inner.build()));
    CHECK(f.label.set_classes("big"));
    CHECK(f.label.set_style(style::margin, 1.0f));
    CHECK(f.box.set_style(style::text_color, rgba8(255, 255, 255)));

    CHECK(style_text(f.label) ==
          "background\t#09090980\tButton\n"
          "radius\tno such variable\tButton $nowhere\n"
          "padding\t1 2 3 4\t*.big\n"
          "margin\t1 1 1 1\town\n"
          "text_color\t#ffffff\tfrom Panel: own\n"
          "text_size\t12.5\tfrom Panel: Panel\n"
          "focus_ring::border_width\t2\tButton::focus_ring\n");

    Event e;
    e.type = EventType::pointer_move;
    e.pos = {95, 25};
    f.label.set_takes_pointer(true);
    f.router.handle(e);
    CHECK(selector_of(f.label) == "Button.big:hover");
    CHECK(style_text(f.label).starts_with("background\t#0102ff\tButton:hover $accent\n"));
}
