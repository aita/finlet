#include "finlet/theme.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

#include "finlet/text.hpp"
#include "json.hpp"

namespace finlet {

namespace {

struct Loader {
    Styles &styles;
    ThemeImages *images;
    std::string &error;

    bool fail(std::string_view where, std::string_view what) {
        error = std::string(where) + ": " + std::string(what);
        return false;
    }

    bool numbers(const Json &j, float (&out)[4], std::size_t &count) const {
        count = j.items.size();
        if (j.kind != Json::Kind::array || (count != 2 && count != 4)) return false;
        for (std::size_t i = 0; i < count; ++i) {
            if (j.items[i].kind != Json::Kind::number) return false;
            out[i] = static_cast<float>(j.items[i].number);
        }
        return true;
    }
    /* A value; `font`: a string is a family. */
    bool value(const Json &j, bool font, std::string_view where, StyleValue &out) {
        float n[4];
        std::size_t count = 0;
        switch (j.kind) {
        case Json::Kind::null: out = std::monostate{}; return true;
        case Json::Kind::number: out = static_cast<float>(j.number); return true;
        case Json::Kind::string:
            if (font) {
                out = FontRef{styles.name(j.string), 0};
                return true;
            }
            if (auto c = color_from(j.string)) {
                out = *c;
                return true;
            }
            return fail(where, "\"" + j.string + "\" is no colour");
        case Json::Kind::array:
            if (!numbers(j, n, count)) return fail(where, "2 or 4 numbers expected");
            if (count == 2) out = vec2(n[0], n[1]);
            else out = edges(n[0], n[1], n[2], n[3]);
            return true;
        case Json::Kind::object: {
            const Json *slice = j.get("nine_slice");
            if (!slice) {
                std::string why;
                return read_style_object(j, out, why) || fail(where, why);
            }
            const Json *image = slice->get("image"), *insets = slice->get("insets");
            NineSlice s;
            if (!image || image->kind != Json::Kind::string || !insets) return fail(where, "a nine_slice has an image and insets");
            if (insets->kind == Json::Kind::number) {
                auto all = static_cast<float>(insets->number);
                s.insets = edges(all, all, all, all);
            } else if (numbers(*insets, n, count)) {
                s.insets = count == 2 ? edges(n[0], n[1], n[0], n[1]) : edges(n[0], n[1], n[2], n[3]);
            } else {
                return fail(where, "insets are 1, 2 or 4 numbers");
            }
            if (!images || !images->find(image->string, s.texture, s.size))
                return fail(where, "the picture \"" + image->string + "\" was not found");
            out = s;
            return true;
        }
        default: return fail(where, "not a style value");
        }
    }
    static std::string_view reason(StyleError e) {
        switch (e) {
        case StyleError::bad_selector: return "not a selector";
        case StyleError::unknown_state: return "a state that no widget has";
        case StyleError::unknown_part: return "a part that no widget has";
        case StyleError::two_parts: return "a selector with two parts";
        case StyleError::unknown_value: return "a style value that no widget has";
        case StyleError::bad_value: return "not a value of this kind";
        case StyleError::bad_name: return "not a name";
        default: return "";
        }
    }
    bool load(const Json &j, ThemeBuilder &builder) {
        if (j.kind != Json::Kind::object) return fail("theme", "an object expected");
        const Json *format = j.get("format"), *version = j.get("version");
        if (format && format->string != "finlet.theme") return fail("theme", "its format is not \"finlet.theme\"");
        if (version && version->number != 1.0) return fail("theme", "a version that this Finlet does not read");
        for (const std::string &key : j.keys)
            if (key != "format" && key != "version" && key != "vars" && key != "rules") return fail(key, "a theme has no such part");
        if (const Json *vars = j.get("vars"))
            for (std::size_t i = 0; i < vars->keys.size(); ++i) {
                StyleValue v;
                if (!value(vars->items[i], false, vars->keys[i], v)) return false;
                if (StyleError e = builder.variable(vars->keys[i], v); e != StyleError::none) return fail(vars->keys[i], reason(e));
            }
        const Json *rules = j.get("rules");
        if (!rules) return true;
        for (std::size_t r = 0; r < rules->keys.size(); ++r) {
            const std::string &selector = rules->keys[r];
            const Json &rule = rules->items[r];
            if (rule.kind != Json::Kind::object) return fail(selector, "an object of style values expected");
            for (std::size_t i = 0; i < rule.keys.size(); ++i) {
                const std::string &name = rule.keys[i];
                const std::string where = selector + " " + name;
                const Json &item = rule.items[i];
                StyleError e;
                if (item.kind == Json::Kind::string && item.string.starts_with('$')) {
                    e = builder.set_variable(selector, name, std::string_view(item.string).substr(1));
                } else {
                    StyleValue v;
                    if (!value(item, styles.value_kind(styles.find(name)) == StyleKind::font, where, v)) return false;
                    e = builder.set(selector, name, v);
                }
                if (e != StyleError::none) return fail(where, reason(e));
            }
        }
        return true;
    }
};

// ---- Finlet's own ----

constexpr std::string_view dark_vars = R"({"vars": {
    "text": "#e8eaf0", "text_dim": "#7f8598", "text_off": "#6b7080", "text_soft": "#a9aebd",
    "accent": "#5b8def", "accent_hover": "#74a0f5", "accent_held": "#4775d1", "accent_off": "#4a5064",
    "accent_soft": "#5b8def70", "selected": "#3d66bd", "on_accent": "#ffffff", "ring": "#9dbeff", "link": "#82aaff",
    "panel": "#262932f2", "panel_solid": "#23252d", "header": "#1a1c22", "popup": "#2a2d37", "line": "#3a3f4d", "edge": "#5d647a",
    "fill": "#363b4a", "fill_hover": "#424859", "fill_held": "#2b2f3b", "fill_off": "#2a2d36",
    "track": "#4b5163", "knob": "#f2f4f9", "knob_hover": "#ffffff",
    "input": "#191b21", "input_focus": "#1b1e25", "input_off": "#22242b",
    "good": "#4fb87a", "bad": "#e5686a", "hover": "#ffffff12", "bar": "#ffffff50", "bar_hover": "#ffffff90", "bar_track": "#00000000",
    "shade": "#00000090",
    "popup_shadow": {"color": "#00000070", "offset": [0, 4], "blur": 14},
    "window_shadow": {"color": "#00000080", "offset": [0, 10], "blur": 30}
}})";
constexpr std::string_view light_vars = R"({"vars": {
    "text": "#1f222b", "text_dim": "#8a90a0", "text_off": "#a3a8b5", "text_soft": "#5b6172",
    "accent": "#3468d6", "accent_hover": "#4a7be2", "accent_held": "#2857bb", "accent_off": "#b6bccb",
    "accent_soft": "#3468d650", "selected": "#3468d6", "on_accent": "#ffffff", "ring": "#7da2f0", "link": "#2857bb",
    "panel": "#fbfbfdf5", "panel_solid": "#f7f8fa", "header": "#e9ebf0", "popup": "#ffffff", "line": "#d5d9e2", "edge": "#a4abbc",
    "fill": "#ffffff", "fill_hover": "#eef2fb", "fill_held": "#dde4f3", "fill_off": "#f0f1f4",
    "track": "#c3c9d6", "knob": "#ffffff", "knob_hover": "#ffffff",
    "input": "#ffffff", "input_focus": "#ffffff", "input_off": "#f0f1f4",
    "good": "#2f9e5e", "bad": "#d23f42", "hover": "#1f222b10", "bar": "#1f222b50", "bar_hover": "#1f222b88", "bar_track": "#00000000",
    "shade": "#1f222b60",
    "popup_shadow": {"color": "#1f222b38", "offset": [0, 4], "blur": 14},
    "window_shadow": {"color": "#1f222b48", "offset": [0, 10], "blur": 30}
}})";
constexpr std::string_view widget_rules = R"({"rules": {
    "*": {"text_color": "$text", "text_size": 14, "transition": 0.1},
    "*:disabled": {"text_color": "$text_off"},
    "*::focus_ring": {"border_color": "$ring", "border_width": 2},
    "Flex": {"gap": 8}, "Grid": {"gap": 8},
    "Panel": {"background": "$panel", "radius": 8, "border_color": "$line", "border_width": 1},
    "Button": {"background": "$fill", "radius": 5, "padding": [14, 5], "border_color": "$edge", "border_width": 1},
    "Button:hover": {"background": "$fill_hover"},
    "Button:held": {"background": "$fill_held"},
    "Button:checked": {"background": "$selected", "text_color": "$on_accent", "border_color": "$selected"},
    "Button:disabled": {"background": "$fill_off", "text_color": "$text_off", "border_color": "$line"},
    "Button.primary": {"background": "$accent", "text_color": "$on_accent", "border_color": "$accent"},
    "Button.primary:hover": {"background": "$accent_hover", "border_color": "$accent_hover"},
    "Button.primary:held": {"background": "$accent_held", "border_color": "$accent_held"},
    "Button.flat": {"background": null, "border_width": 0},
    "Button.flat:hover": {"background": "$hover"},
    "Button.arrow": {"padding": [5, 5]},
    "Button.picture": {"padding": [5, 5]},
    "Link": {"background": null, "border_width": 0, "padding": 0, "radius": 2, "text_color": "$link"},
    "RichText::link": {"text_color": "$link"}, "RichText::code": {"background": "$hover"},
    "Selectable": {"background": null, "border_width": 0, "radius": 4, "padding": [8, 3]},
    "Selectable:hover": {"background": "$hover"},
    "Selectable:checked": {"background": "$selected", "text_color": "$on_accent"},
    "Spinner": {"text_color": "$accent", "thickness": 20},
    "Checkbox": {"gap": 8, "radius": 4},
    "Checkbox::box": {"background": "$input", "radius": 4, "border_color": "$edge", "border_width": 1},
    "Checkbox:hover::box": {"border_color": "$accent"},
    "Checkbox:checked::box": {"background": "$accent", "border_color": "$accent"},
    "Checkbox:mixed::box": {"background": "$accent", "border_color": "$accent"},
    "Checkbox:disabled::box": {"background": "$fill_off", "border_color": "$line"},
    "Checkbox::mark": {"border_color": "$on_accent"},
    "Checkbox:disabled::mark": {"border_color": "$text_off"},
    "RadioButton": {"gap": 8, "radius": 4},
    "RadioButton::ring": {"background": "$input", "border_color": "$edge", "border_width": 1},
    "RadioButton:hover::ring": {"border_color": "$accent"},
    "RadioButton:checked::ring": {"background": "$accent", "border_color": "$accent"},
    "RadioButton:disabled::ring": {"background": "$fill_off", "border_color": "$line"},
    "RadioButton::dot": {"background": "$on_accent"},
    "Toggle": {"gap": 8, "ease": 0.12, "radius": 4},
    "Toggle::track": {"background": "$input", "border_color": "$edge", "border_width": 1},
    "Toggle:hover::track": {"border_color": "$accent"},
    "Toggle:checked::track": {"background": "$accent", "border_color": "$accent"},
    "Toggle:disabled::track": {"background": "$fill_off", "border_color": "$line"},
    "Toggle:checked:disabled::track": {"background": "$accent_off", "border_color": "$accent_off"},
    "Toggle::knob": {"background": "$text_soft"},
    "Toggle:checked::knob": {"background": "$on_accent"},
    "Toggle:disabled::knob": {"background": "$text_off"},
    "Slider": {"thickness": 20, "track_height": 4, "radius": 4},
    "Slider::track": {"background": "$track"},
    "Slider::fill": {"background": "$accent"},
    "Slider:disabled::fill": {"background": "$accent_off"},
    "Slider::knob": {"background": "$knob", "border_color": "$edge", "border_width": 1},
    "Slider:hover::knob": {"background": "$knob_hover", "border_color": "$accent"},
    "Slider:disabled::knob": {"background": "$text_off", "border_color": "$line"},
    "ProgressBar": {"thickness": 8, "radius": 4, "background": "$track", "text_size": 12},
    "ProgressBar::fill": {"background": "$good", "text_color": "$on_accent"},
    "Scroll": {"bar_width": 6, "bar_gap": 6},
    "Scroll::bar": {"background": "$bar"},
    "Scroll:hover::bar": {"background": "$bar_hover"},
    "Scroll::track": {"background": "$bar_track"},
    "ListView": {"background": "$input", "radius": 6, "padding": 4, "border_color": "$line", "border_width": 1},
    "ListRow": {"padding": [6, 0], "radius": 4},
    "ListRow:hover": {"background": null},
    "ListRow:selected": {"background": "$selected", "text_color": "$on_accent"},
    "ListRow:current": {"border_color": "$ring", "border_width": 1},
    "TreeView": {"indent": 16},
    "TextInput": {"background": "$input", "radius": 5, "padding": [8, 5], "border_color": "$edge", "border_width": 1},
    "TextInput:focus": {"background": "$input_focus", "border_color": "$accent"},
    "TextInput:disabled": {"background": "$input_off", "border_color": "$line"},
    "TextInput:invalid": {"border_color": "$bad"},
    "TextInput::placeholder": {"text_color": "$text_dim"},
    "TextInput::selection": {"background": "$accent_soft"},
    "TextInput::caret": {"border_color": "$text"},
    "DragNumber": {"background": "$fill", "padding": [6, 5]},
    "DragNumber:hover": {"background": "$fill_hover"},
    "DragNumber:focus": {"background": "$input_focus", "border_color": "$accent"},
    "SpinBox": {"background": "$input", "radius": 5, "padding": [8, 5], "repeat_delay": 0.4, "repeat_interval": 0.06,
                "border_color": "$edge", "border_width": 1},
    "SpinBox:focus": {"border_color": "$accent"},
    "SpinBox:disabled": {"background": "$input_off", "border_color": "$line"},
    "SpinBox::button": {"background": null, "radius": 3},
    "SpinBox:hover::button": {"background": "$hover"},
    "SpinBox:held::button": {"background": "$fill"},
    "SpinBox:disabled::button": {"background": null},
    "SpinBox::sign": {"border_color": "$text_soft"},
    "SpinBox:disabled::sign": {"border_color": "$text_off"},
    "Dropdown": {"background": "$fill", "radius": 5, "padding": [10, 5], "border_color": "$edge", "border_width": 1},
    "Dropdown:hover": {"background": "$fill_hover"},
    "Dropdown:held": {"background": "$fill_held"},
    "Dropdown:disabled": {"background": "$fill_off", "border_color": "$line"},
    "Dropdown::marker": {"background": "$text_soft"},
    "MenuBar": {"background": "$header", "text_size": 13, "padding": [6, 3]},
    "MenuTitle": {"background": null, "radius": 4, "padding": [10, 4]},
    "MenuTitle:hover": {"background": "$hover"},
    "MenuTitle:checked": {"background": "$fill_hover"},
    "MenuPanel": {"shadow": "$popup_shadow", "background": "$popup", "radius": 8, "padding": 5, "border_color": "$edge", "border_width": 1},
    "MenuItem": {"radius": 4, "padding": [10, 5], "text_size": 13, "gap": 8},
    "MenuItem:current": {"background": "$selected", "text_color": "$on_accent"},
    "MenuItem::shortcut": {"text_color": "$text_dim"},
    "MenuItem:current::shortcut": {"text_color": "$on_accent"},
    "MenuSeparator": {"background": "$line", "thickness": 9, "text_size": 12, "text_color": "$text_soft"},
    "Tooltip": {"shadow": "$popup_shadow", "background": "$popup", "text_size": 13, "radius": 5, "padding": [9, 6], "border_color": "$edge",
                "border_width": 1, "delay": 0.6},
    "Split": {"thickness": 7},
    "Split::divider": {"background": null, "border_color": "$line"},
    "Split:hover::divider": {"border_color": "$accent"},
    "Split:held::divider": {"border_color": "$accent"},
    "Tabs": {"background": "$panel_solid", "tab_height": 34},
    "Tabs::strip": {"background": "$header", "border_color": "$edge"},
    "Tabs::tab": {"background": "$fill_off", "text_size": 13, "text_color": "$text_soft"},
    "Tabs:selected::tab": {"background": "$panel_solid", "text_color": "$text", "border_color": "$accent"},
    "TabPage": {"padding": 12},
    "DockStack": {"background": "$panel_solid", "tab_height": 30},
    "DockStack:floating": {"shadow": "$window_shadow", "radius": 8, "border_color": "$edge", "border_width": 1},
    "DockStack::strip": {"background": "$header", "border_color": "$edge"},
    "DockStack::tab": {"background": "$fill_off", "text_size": 13, "text_color": "$text_soft"},
    "DockStack:selected::tab": {"background": "$panel_solid", "text_color": "$text", "border_color": "$accent"},
    "DockTarget": {"background": "$accent_soft", "border_color": "$accent", "border_width": 2, "radius": 6},
    "Collapsing": {"radius": 5, "padding": [6, 5]},
    "Collapsing:hover": {"background": "$hover"},
    "InnerWindow": {"background": "$panel_solid", "radius": 8.5, "border_color": "$edge", "border_width": 1, "tab_height": 32},
    "InnerWindow::shadow": {"shadow": "$window_shadow", "radius": 8.5},
    "InnerWindow:disabled::bar": {"text_color": "$text_dim"},
    "FrameButton:hover": {"background": "$hover"}, "FrameButton:held": {"background": "$fill_held"},
    "FrameButton.close:hover": {"background": "#c42b1c", "text_color": "#ffffff"},
    "FrameButton.close:held": {"background": "#a9261a", "text_color": "#ffffff"},
    "InnerWindow::bar": {"background": "$header", "text_size": 13},
    "ZoomView": {"background": "$header"},
    "Table": {"background": "$input", "radius": 6, "border_color": "$line", "border_width": 1, "padding": 1},
    "TableHeader": {"background": "$header", "radius": 5, "text_size": 13, "text_color": "$text_soft", "border_color": "$line"},
    "TableRows": {"background": null, "border_width": 0, "padding": 0, "radius": 0},
    "Plot": {"background": "$input", "radius": 6, "border_color": "$line", "border_width": 1},
    "Plot::grid": {"background": "$line"},
    "Plot::tick": {"text_size": 11, "text_color": "$text_soft"},
    "Plot::legend": {"background": "$panel", "radius": 5, "text_size": 12, "border_color": "$line", "border_width": 1},
    "Calendar": {"background": "$popup", "radius": 8, "padding": 8, "border_color": "$edge", "border_width": 1},
    "Calendar::weekday": {"text_size": 12, "text_color": "$text_dim"},
    "Calendar::day": {"radius": 13, "text_size": 13},
    "Calendar:selected::day": {"background": "$selected", "text_color": "$on_accent"},
    "ColorSwatch": {"radius": 5, "border_color": "$edge", "border_width": 1, "thickness": 28},
    "Canvas": {"background": "$header"},
    "Dialog": {"shadow": "$window_shadow", "background": "$panel_solid", "radius": 10, "padding": 20, "gap": 16, "border_color": "$edge", "border_width": 1},
    "Shade": {"background": "$shade"},
    "Heading": {"text_size": 18}
}})";

// Over the above: like the widgets of desktop systems, small and square.
constexpr std::string_view slate_dark_vars = R"({"vars": {
    "text": "#ececec", "text_dim": "#909090", "text_off": "#808080", "text_soft": "#c4c4c4",
    "accent": "#3b8fd6", "accent_hover": "#55a2e2", "accent_held": "#2f79b8", "accent_off": "#5a5f64",
    "accent_soft": "#3b8fd670", "selected": "#2d74b0", "on_accent": "#ffffff", "ring": "#6bb4ec", "link": "#6bb4ec",
    "panel": "#383838", "panel_solid": "#353535", "header": "#2b2b2b", "popup": "#3a3a3a", "line": "#1f1f1f", "edge": "#1a1a1a",
    "fill": "#4a4a4a", "fill_hover": "#555555", "fill_held": "#2e2e2e", "fill_off": "#3c3c3c",
    "track": "#242424", "knob": "#5e5e5e", "knob_hover": "#6e6e6e",
    "input": "#262626", "input_focus": "#262626", "input_off": "#323232",
    "good": "#3b8fd6", "bad": "#e06c6c", "hover": "#ffffff14", "bar": "#ffffff48", "bar_hover": "#ffffff80", "bar_track": "#00000030",
    "shade": "#00000080",
    "popup_shadow": {"color": "#00000080", "offset": [0, 4], "blur": 10},
    "window_shadow": {"color": "#00000090", "offset": [0, 10], "blur": 26}
}})";
constexpr std::string_view slate_light_vars = R"({"vars": {
    "text": "#1c1c1c", "text_dim": "#8c8c8c", "text_off": "#a0a0a0", "text_soft": "#4c4c4c",
    "accent": "#2f83c5", "accent_hover": "#4395d5", "accent_held": "#266ca4", "accent_off": "#b4bcc4",
    "accent_soft": "#2f83c550", "selected": "#2f83c5", "on_accent": "#ffffff", "ring": "#5aa5de", "link": "#1f6aa5",
    "panel": "#f3f3f3", "panel_solid": "#efefef", "header": "#e0e0e0", "popup": "#fafafa", "line": "#bdbdbd", "edge": "#a6a6a6",
    "fill": "#fbfbfb", "fill_hover": "#ffffff", "fill_held": "#d8d8d8", "fill_off": "#ebebeb",
    "track": "#d0d0d0", "knob": "#fbfbfb", "knob_hover": "#ffffff",
    "input": "#ffffff", "input_focus": "#ffffff", "input_off": "#ececec",
    "good": "#2f83c5", "bad": "#c93a3a", "hover": "#00000010", "bar": "#00000048", "bar_hover": "#00000080", "bar_track": "#0000000c",
    "shade": "#00000050",
    "popup_shadow": {"color": "#00000040", "offset": [0, 4], "blur": 10},
    "window_shadow": {"color": "#00000050", "offset": [0, 10], "blur": 26}
}})";
constexpr std::string_view slate_rules = R"({"rules": {
    "*": {"text_size": 13}, "*::focus_ring": {"border_width": 1},
    "Flex": {"gap": 6}, "Grid": {"gap": 6},
    "Panel": {"radius": 3},
    "Button": {"radius": 3, "padding": [12, 4]},
    "Checkbox": {"radius": 2}, "Checkbox::box": {"radius": 2},
    "Checkbox:checked::box": {"background": "$input", "border_color": "$edge"},
    "Checkbox:mixed::box": {"background": "$input", "border_color": "$edge"},
    "Checkbox::mark": {"border_color": "$text"},
    "RadioButton:checked::ring": {"background": "$input", "border_color": "$edge"},
    "RadioButton::dot": {"background": "$text"},
    "Slider": {"thickness": 18}, "Slider::track": {"border_color": "$line", "border_width": 1},
    "ProgressBar": {"thickness": 14, "radius": 2},
    "Scroll": {"bar_width": 8},
    "ListView": {"radius": 2, "padding": 1}, "ListRow": {"radius": 0},
    "Selectable": {"radius": 0},
    "TextInput": {"radius": 2, "padding": [6, 4]}, "DragNumber": {"radius": 3},
    "SpinBox": {"radius": 2, "padding": [6, 4]}, "SpinBox::button": {"radius": 1},
    "Dropdown": {"radius": 3, "padding": [8, 4]},
    "MenuTitle": {"radius": 0}, "MenuPanel": {"radius": 2, "padding": 2}, "MenuItem": {"radius": 0},
    "Tooltip": {"radius": 2},
    "Split": {"thickness": 6},
    "Tabs": {"tab_height": 28, "tab_line": 0, "tab_gap": 0}, "Tabs::strip": {"background": "$panel_solid", "border_color": "$line"},
    "Tabs::tab": {"background": "$header", "border_color": "$line", "border_width": 1},
    "Tabs:selected::tab": {"border_color": "$line"},
    "DockStack": {"tab_height": 26, "tab_line": 0, "tab_gap": 0}, "DockStack:floating": {"radius": 8},
    "DockStack::strip": {"border_color": "$line"},
    "DockStack::tab": {"background": "$header", "border_color": "$line", "border_width": 1},
    "DockStack:selected::tab": {"border_color": "$line"},
    "DockTarget": {"radius": 2},
    "Collapsing": {"radius": 2},
    "InnerWindow": {"tab_height": 30},
    "Table": {"radius": 2}, "TableHeader": {"radius": 1}, "Plot": {"radius": 2},
    "Calendar": {"radius": 2}, "Calendar::day": {"radius": 2},
    "ColorSwatch": {"radius": 2, "thickness": 24},
    "Dialog": {"radius": 4, "padding": 14, "gap": 12}
}})";
// Over the first: after Material Design's shapes, round and roomy, in a coral pink.
constexpr std::string_view coral_dark_vars = R"({"vars": {
    "text": "#eee3e0", "text_dim": "#a2928e", "text_off": "#7d706d", "text_soft": "#d6c6c1",
    "accent": "#ff9d8a", "accent_hover": "#ffb3a3", "accent_held": "#f08672", "accent_off": "#54453f",
    "accent_soft": "#ff9d8a48", "selected": "#643a32", "on_accent": "#4d150b", "ring": "#ff9d8a", "link": "#ff9d8a",
    "panel": "#251e1d", "panel_solid": "#191312", "header": "#191312", "popup": "#302725", "line": "#52433f", "edge": "#a2928e",
    "fill": "#573a34", "fill_hover": "#66463f", "fill_held": "#49302b", "fill_off": "#2f2725",
    "track": "#573a34", "knob": "#ff9d8a", "knob_hover": "#ffb3a3",
    "input": "#1f1817", "input_focus": "#1f1817", "input_off": "#1f1817",
    "good": "#ff9d8a", "bad": "#ff6b93", "hover": "#eee3e014", "bar": "#eee3e048", "bar_hover": "#eee3e080", "bar_track": "#00000000",
    "shade": "#00000090", "on_selected": "#ffe0d9",
    "popup_shadow": {"color": "#00000080", "offset": [0, 4], "blur": 16},
    "window_shadow": {"color": "#00000090", "offset": [0, 10], "blur": 36}
}})";
constexpr std::string_view coral_light_vars = R"({"vars": {
    "text": "#261917", "text_dim": "#836f6a", "text_off": "#ab9c98", "text_soft": "#57443f",
    "accent": "#ff8b7b", "accent_hover": "#ff9d8f", "accent_held": "#f07666", "accent_off": "#d3c5c1",
    "accent_soft": "#ff8b7b60", "selected": "#ffd8d0", "on_accent": "#43100a", "ring": "#e0604f", "link": "#b23c2e",
    "panel": "#fbeeeb", "panel_solid": "#fffaf8", "header": "#fffaf8", "popup": "#fbeeeb", "line": "#dcc8c2", "edge": "#836f6a",
    "fill": "#ffdcd5", "fill_hover": "#fccdc4", "fill_held": "#f3bbb0", "fill_off": "#f1e7e4",
    "track": "#f6d6cf", "knob": "#f07666", "knob_hover": "#ff8b7b",
    "input": "#fffaf8", "input_focus": "#fffaf8", "input_off": "#fffaf8",
    "good": "#ff8b7b", "bad": "#a3123f", "hover": "#26191712", "bar": "#26191748", "bar_hover": "#26191780", "bar_track": "#00000000",
    "shade": "#00000060", "on_selected": "#3a120b",
    "popup_shadow": {"color": "#26191740", "offset": [0, 4], "blur": 16},
    "window_shadow": {"color": "#26191748", "offset": [0, 10], "blur": 36}
}})";
constexpr std::string_view coral_rules = R"({"rules": {
    "Flex": {"gap": 10}, "Grid": {"gap": 10},
    "Panel": {"radius": 12, "border_width": 0},
    "Button": {"radius": 20, "padding": [20, 8], "border_width": 0},
    "Button:checked": {"background": "$accent", "text_color": "$on_accent"},
    "Button.arrow": {"padding": [8, 8]}, "Button.picture": {"padding": [8, 8]},
    "Link": {"padding": 0, "radius": 4}, "Selectable": {"radius": 8, "padding": [12, 6]},
    "Selectable:checked": {"background": "$selected", "text_color": "$on_selected"},
    "Checkbox": {"gap": 10}, "Checkbox::box": {"background": null, "radius": 3, "border_width": 2},
    "Checkbox:disabled::box": {"background": null},
    "RadioButton": {"gap": 10}, "RadioButton::ring": {"background": null, "border_width": 2},
    "RadioButton:checked::ring": {"background": null}, "RadioButton:disabled::ring": {"background": null},
    "RadioButton::dot": {"background": "$accent"},
    "Toggle::track": {"background": "$fill_off", "border_width": 2}, "Toggle::knob": {"background": "$edge"},
    "Slider": {"thickness": 22}, "Slider::knob": {"border_width": 0},
    "ProgressBar": {"thickness": 6, "radius": 3},
    "ListView": {"radius": 12, "padding": 6}, "ListRow": {"radius": 8, "padding": [10, 0]},
    "ListRow:selected": {"text_color": "$on_selected"},
    "TextInput": {"radius": 4, "padding": [12, 8]}, "TextInput:focus": {"border_width": 2},
    "DragNumber": {"radius": 8, "padding": [10, 8], "border_width": 0}, "DragNumber:focus": {"border_width": 2},
    "SpinBox": {"radius": 4, "padding": [12, 8]}, "SpinBox:focus": {"border_width": 2}, "SpinBox::button": {"radius": 12},
    "Dropdown": {"background": "$input", "radius": 4, "padding": [12, 8]}, "Dropdown:hover": {"background": "$input"},
    "MenuBar": {"padding": [8, 4]}, "MenuTitle": {"radius": 14, "padding": [12, 6]},
    "MenuPanel": {"radius": 6, "padding": [0, 6], "border_width": 0},
    "MenuItem": {"radius": 0, "padding": [14, 8]}, "MenuItem:current": {"text_color": "$on_selected"},
    "MenuItem:current::shortcut": {"text_color": "$on_selected"},
    "Tooltip": {"radius": 4, "border_width": 0},
    "Tabs": {"tab_height": 42, "tab_line": 3, "tab_line_low": 1}, "Tabs::tab": {"text_size": 14, "background": null},
    "Tabs::strip": {"border_color": "$line"}, "DockStack::strip": {"border_color": "$line"}, "DockStack::tab": {"background": null},
    "Tabs:selected::tab": {"text_color": "$link"}, "TabPage": {"padding": 16},
    "DockStack": {"tab_height": 36, "tab_line": 3, "tab_line_low": 1}, "DockStack:floating": {"radius": 12},
    "DockStack:selected::tab": {"text_color": "$link"},
    "Collapsing": {"radius": 8, "padding": [8, 8]},
    "InnerWindow": {"background": "$popup", "radius": 12, "tab_height": 36, "border_color": "$line"},
    "InnerWindow::bar": {"background": "$popup"}, "InnerWindow::shadow": {"radius": 12},
    "Table": {"radius": 12}, "TableHeader": {"background": "$panel", "radius": 11},
    "Plot": {"radius": 12}, "Plot::legend": {"radius": 8},
    "Calendar": {"radius": 16, "padding": 12, "border_width": 0},
    "Calendar:selected::day": {"background": "$accent"},
    "ColorSwatch": {"radius": 8, "thickness": 32, "border_color": "$line"},
    "Dialog": {"background": "$popup", "radius": 24, "padding": 24, "border_width": 0}
}})";

}  // namespace

std::optional<Color> color_from(std::string_view s) noexcept {
    if ((s.size() != 7 && s.size() != 9) || s[0] != '#') return std::nullopt;
    std::uint32_t v = 0;
    auto [stop, problem] = std::from_chars(s.data() + 1, s.data() + s.size(), v, 16);
    if (problem != std::errc{} || stop != s.data() + s.size()) return std::nullopt;
    return color_hex(s.size() == 7 ? v << 8 | 0xFF : v);
}
std::string color_text(Color color) {
    const auto c = as<basic::Color>(color);
    std::string out = "#";
    for (std::uint8_t v : {c.r, c.g, c.b, c.a}) {
        out += "0123456789abcdef"[v >> 4];
        out += "0123456789abcdef"[v & 15];
    }
    return out;
}

bool read_style_object(const Json &j, StyleValue &out, std::string &error) {
    const auto fail = [&error](std::string text) {
        error = std::move(text);
        return false;
    };
    const auto pair = [&](const char *key, Vec2 &v) {
        const Json *p = j.get(key);
        if (!p) return true;
        if (p->kind != Json::Kind::array || p->items.size() != 2 || p->items[0].kind != Json::Kind::number ||
            p->items[1].kind != Json::Kind::number)
            return fail(std::string(key) + " is two numbers");
        v = vec2(static_cast<float>(p->items[0].number), static_cast<float>(p->items[1].number));
        return true;
    };
    const auto colour = [&](const Json &c, Color &v) {
        const std::optional<Color> found = c.kind == Json::Kind::string ? color_from(c.string) : std::nullopt;
        if (found) v = *found;
        return found || fail(c.kind == Json::Kind::string ? "\"" + c.string + "\" is no colour" : "a colour is wanted, as \"#rrggbb\"");
    };
    const auto only = [&](std::initializer_list<std::string_view> names) {
        for (const std::string &key : j.keys)
            if (std::find(names.begin(), names.end(), key) == names.end()) return fail("there is no \"" + key + "\" in it");
        return true;
    };
    if (const Json *list = j.get("gradient")) {
        Gradient g;
        if (!only({"gradient", "from", "to", "at"}) || !pair("from", g.from) || !pair("to", g.to)) return false;
        const Json *at = j.get("at");
        if (list->kind != Json::Kind::array || list->items.size() < 2 || list->items.size() > Gradient::most)
            return fail("a gradient has 2 to " + std::to_string(Gradient::most) + " colours");
        if (at && (at->kind != Json::Kind::array || at->items.size() != list->items.size()))
            return fail("\"at\" has a number for each colour");
        Color colors[Gradient::most];
        float places[Gradient::most];
        for (std::size_t i = 0; i < list->items.size(); ++i) {
            if (!colour(list->items[i], colors[i])) return false;
            if (at && at->items[i].kind != Json::Kind::number) return fail("\"at\" has a number for each colour");
            if (at) places[i] = static_cast<float>(at->items[i].number);
        }
        const std::size_t n = list->items.size();
        out = gradient({colors, n}, g.from, g.to, {places, at ? n : 0});
        return true;
    }
    const Json *color = j.get("color");
    if (!color) return fail("a gradient or a shadow has \"gradient\" or \"color\"");
    Shadow s;
    if (!only({"color", "offset", "blur", "spread"}) || !colour(*color, s.color) || !pair("offset", s.offset)) return false;
    for (auto [key, v] : {std::pair{"blur", &s.blur}, std::pair{"spread", &s.spread}})
        if (const Json *n = j.get(key)) {
            if (n->kind != Json::Kind::number) return fail(std::string(key) + " is a number");
            *v = static_cast<float>(n->number);
        }
    out = s;
    return true;
}

Json style_json(const StyleValue &value) {
    const auto list = [](std::initializer_list<float> all) {
        Json out = Json::of(Json::Kind::array);
        for (float v : all) out.items.push_back(Json::of(static_cast<double>(v)));
        return out;
    };
    const auto pair = [&](Vec2 v) {
        const auto b = as<basic::Vec2>(v);
        return list({b.x, b.y});
    };
    if (const float *n = std::get_if<float>(&value)) return Json::of(static_cast<double>(*n));
    if (const Vec2 *v = std::get_if<Vec2>(&value)) return pair(*v);
    if (const Edges *e = std::get_if<Edges>(&value))
        return list({static_cast<float>(e->left), static_cast<float>(e->top), static_cast<float>(e->right), static_cast<float>(e->bottom)});
    if (const Color *c = std::get_if<Color>(&value)) return Json::of(std::string_view(color_text(*c)));
    Json out = Json::of(Json::Kind::object);
    if (const Gradient *g = std::get_if<Gradient>(&value)) {
        Json colors = Json::of(Json::Kind::array), at = colors;
        for (std::size_t i = 0; i < g->count; ++i) {
            colors.items.push_back(Json::of(std::string_view(color_text(g->colors[i]))));
            at.items.push_back(Json::of(static_cast<double>(g->at[i])));
        }
        out.put("gradient", std::move(colors));
        out.put("from", pair(g->from));
        out.put("to", pair(g->to));
        out.put("at", std::move(at));
        return out;
    }
    if (const Shadow *s = std::get_if<Shadow>(&value)) {
        out.put("color", Json::of(std::string_view(color_text(s->color))));
        out.put("offset", pair(s->offset));
        out.put("blur", Json::of(static_cast<double>(s->blur)));
        out.put("spread", Json::of(static_cast<double>(s->spread)));
        return out;
    }
    return {};
}

std::optional<StyleValue> parse_style_value(std::string_view json, std::string &error) {
    Json j;
    StyleValue out;
    if (!read_json(json, j, error)) return std::nullopt;
    if (j.kind == Json::Kind::object) {
        if (!read_style_object(j, out, error)) return std::nullopt;
        return out;
    }
    if (j.kind == Json::Kind::null) return out;
    if (j.kind == Json::Kind::number) return StyleValue(static_cast<float>(j.number));
    if (j.kind == Json::Kind::string) {
        if (const std::optional<Color> c = color_from(j.string)) return StyleValue(*c);
        error = "\"" + j.string + "\" is no colour";
        return std::nullopt;
    }
    float n[4];
    const std::size_t count = j.items.size();
    bool good = j.kind == Json::Kind::array && (count == 2 || count == 4);
    for (std::size_t i = 0; good && i < count; ++i) {
        good = j.items[i].kind == Json::Kind::number;
        n[i] = static_cast<float>(j.items[i].number);
    }
    if (!good) {
        error = "2 or 4 numbers expected";
        return std::nullopt;
    }
    if (count == 2) return StyleValue(vec2(n[0], n[1]));
    return StyleValue(edges(n[0], n[1], n[2], n[3]));
}
std::string style_value_json(const StyleValue &value) {
    if (std::holds_alternative<std::monostate>(value)) return "null";
    const Json j = style_json(value);
    return j.kind == Json::Kind::null ? std::string() : write_json(j);
}

void declare_widget_styles(Styles &s) {
    for (std::string_view name : {"thickness", "track_height", "tab_height", "indent"}) s.declare_value(name, StyleKind::length);
    for (std::string_view name : {"ease", "delay", "repeat_delay", "repeat_interval", "tab_line", "tab_line_low", "tab_gap"})
        s.declare_value(name, StyleKind::length, false);
    for (std::string_view name : {"box", "mark", "ring", "dot", "track", "knob", "fill", "bar", "placeholder", "selection",
                                  "caret", "button", "sign", "marker", "shortcut", "divider", "strip", "tab", "grid", "tick", "legend",
                                  "weekday", "day", "shadow", "link", "code"})
        s.declare_part(name);
    for (std::string_view name : {"checked", "mixed", "selected", "current", "invalid", "floating"}) s.declare_state(name);
    for (std::string_view name :
         {"Flex", "Grid", "Panel", "Label", "RichText", "Button", "Checkbox", "RadioButton", "Toggle", "Slider", "ProgressBar", "Scroll",
          "ListRow", "TextInput", "SpinBox", "Dropdown", "MenuBar", "MenuTitle", "MenuPanel", "MenuItem", "MenuSeparator",
          "Tooltip", "Split", "Tabs", "TabPage", "DockStack", "DockTarget", "ColorSwatch", "Canvas", "Picture", "Dialog", "Shade", "Spinner", "Collapsing", "InnerWindow", "FrameButton", "ZoomView", "Table",
          "TableHeader", "Plot", "Calendar"})
        s.declare_type(name);
    s.declare_type("Heading", s.find("Label"));
    s.declare_type("Bullet", s.find("Label"));
    s.declare_type("Link", s.find("Button"));
    s.declare_type("Selectable", s.find("Button"));
    s.declare_type("DragNumber", s.find("TextInput"));
    s.declare_type("ListView", s.find("Scroll"));
    s.declare_type("TreeView", s.find("ListView"));
    s.declare_type("TableRows", s.find("ListView"));
}

ThemeRef parse_theme(const StylesRef &styles, std::string_view json, std::string &error, const Theme *base,
                     ThemeImages *images) {
    error.clear();
    Json root;
    if (!styles || !read_json(json, root, error)) return nullptr;
    ThemeBuilder builder(styles);
    if (base && !builder.extend(*base)) {
        error = "the base theme is of other styles";
        return nullptr;
    }
    if (!Loader{*styles, images, error}.load(root, builder)) return nullptr;
    return builder.build();
}

ThemeRef default_theme(const StylesRef &styles, ThemeKind kind, ThemeLook look) {
    declare_widget_styles(*styles);
    const bool light = kind == ThemeKind::light;
    std::string error;
    ThemeRef theme = parse_theme(styles, widget_rules, error);
    auto over = [&](std::string_view json) {
        if (theme) theme = parse_theme(styles, json, error, theme.get());
    };
    if (look == ThemeLook::slate) {
        over(slate_rules);
        over(light ? slate_light_vars : slate_dark_vars);
    } else if (look == ThemeLook::coral) {
        over(coral_rules);
        over(light ? coral_light_vars : coral_dark_vars);
    } else {
        over(light ? light_vars : dark_vars);
    }
    return theme;
}

}  // namespace finlet
