/*
 * Themes: the names that Finlet's widgets are styled by, the themes that come with it, and
 * themes as JSON text:
 *
 *     {"format": "finlet.theme", "version": 1,
 *      "vars": {"accent": "#6e8cdc"},
 *      "rules": {"Button": {"background": "$accent", "padding": [16, 8]},
 *                "Button:hover": {"background": "#8aa4ee"},
 *                "Panel": {"background": {"nine_slice": {"image": "panel.png", "insets": [8, 8, 8, 8]}}}}}
 *
 * Colours are "#rrggbb" or "#rrggbbaa", lengths numbers, sides one number, [x, y] or
 * [left, top, right, bottom]; "$name" is a variable, a font its family's name, and null a
 * background that draws nothing.
 */
#ifndef FINLET_THEME_HPP
#define FINLET_THEME_HPP

#include <string>
#include <string_view>

#include "finlet/memory.hpp"
#include "finlet/style.hpp"

namespace finlet {

/* Declares the types, parts, states and values of Finlet's widgets. */
void declare_widget_styles(Styles &styles);

enum class ThemeKind : unsigned char { dark, light };
enum class ThemeLook : unsigned char {
    tide,
    slate,    // as on desktop systems: small, square, with lines around things
    coral,    // after Material Design: round and roomy, mostly without lines
};

/* The themes that come with Finlet, drawn with shapes only. They declare the widgets' names,
   and give every one of their colours through variables ("accent", "fill", "text", ...). */
ThemeRef default_theme(const StylesRef &styles, ThemeKind kind = ThemeKind::dark, ThemeLook look = ThemeLook::tide);

/* Finds the picture a theme names; false when there is none. */
class ThemeImages {
public:
    virtual ~ThemeImages() = default;
    virtual bool find(std::string_view name, TextureId &texture, Vec2 &size) = 0;
};

/* A theme from JSON text, over `base` (or null). Null when something is wrong, which `error`
   then tells. */
ThemeRef parse_theme(const StylesRef &styles, std::string_view json, std::string &error, const Theme *base = nullptr,
                     ThemeImages *images = nullptr);

/* One style value from JSON, as in a theme: a number, "#rrggbb", [x, y], [left, top, right, bottom], null,
       {"gradient": ["#4060ff", "#20308f"], "from": [0, 0], "to": [0, 1], "at": [0, 1]}
       {"color": "#00000060", "offset": [0, 4], "blur": 12, "spread": 0}      (a shadow)
   None when it is no value, which `error` then tells. (A picture needs a theme.) And back: "" for a value
   that has no JSON of its own (a font, a picture). */
std::optional<StyleValue> parse_style_value(std::string_view json, std::string &error);
std::string style_value_json(const StyleValue &value);

}  // namespace finlet

#endif
