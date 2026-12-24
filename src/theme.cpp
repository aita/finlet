#include "finlet/theme.hpp"

#include <charconv>
#include <cmath>
#include <utility>

#include "finlet/text.hpp"

namespace finlet {

namespace {

// ---- JSON, as much as a theme has ----

struct Json {
    enum class Kind : std::uint8_t { null, boolean, number, string, array, object };
    Kind kind = Kind::null;
    double number = 0.0;
    std::string string;
    Vector<Json> items;
    Vector<std::string> keys;    // of an object, one for each item

    const Json *get(std::string_view key) const noexcept {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == key) return &items[i];
        return nullptr;
    }
};

class JsonReader {
public:
    JsonReader(std::string_view text, std::string &error) : text_(text), error_(error) {}

    bool read(Json &out) {
        if (!value(out, 0)) return false;
        space();
        return at_ == text_.size() || fail("text after the end");
    }

private:
    bool fail(std::string_view what) {
        std::size_t line = 1;
        for (std::size_t i = 0; i < at_ && i < text_.size(); ++i) line += text_[i] == '\n';
        if (error_.empty()) error_ = "line " + std::to_string(line) + ": " + std::string(what);
        return false;
    }
    void space() {
        while (at_ < text_.size() && std::string_view(" \t\r\n").find(text_[at_]) != std::string_view::npos) ++at_;
    }
    bool eat(char c) {
        space();
        if (at_ >= text_.size() || text_[at_] != c) return false;
        ++at_;
        return true;
    }
    bool word(std::string_view w) {
        if (text_.substr(at_, w.size()) != w) return false;
        at_ += w.size();
        return true;
    }
    bool value(Json &out, int depth) {
        if (depth > 16) return fail("nested too deeply");
        space();
        if (at_ >= text_.size()) return fail("a value is missing");
        char c = text_[at_];
        if (c == '{' || c == '[') {
            const char end = c == '{' ? '}' : ']';
            out.kind = c == '{' ? Json::Kind::object : Json::Kind::array;
            ++at_;
            if (eat(end)) return true;
            do {
                if (end == '}') {
                    space();
                    std::string key;
                    if (!string(key)) return false;
                    if (!eat(':')) return fail("':' expected");
                    out.keys.push_back(std::move(key));
                }
                if (!value(out.items.emplace_back(), depth + 1)) return false;
            } while (eat(','));
            return eat(end) || fail(end == '}' ? "'}' expected" : "']' expected");
        }
        if (c == '"') {
            out.kind = Json::Kind::string;
            return string(out.string);
        }
        if (word("null")) return true;
        if (word("true") || word("false")) {
            out.kind = Json::Kind::boolean;
            out.number = c == 't' ? 1.0 : 0.0;
            return true;
        }
        out.kind = Json::Kind::number;
        const char *begin = text_.data() + at_, *end = text_.data() + text_.size();
        auto [stop, problem] = std::from_chars(begin, end, out.number);
        if (problem != std::errc{} || stop == begin || !std::isfinite(out.number)) return fail("a value expected");
        at_ += static_cast<std::size_t>(stop - begin);
        return true;
    }
    bool string(std::string &out) {
        if (at_ >= text_.size() || text_[at_] != '"') return fail("a string expected");
        for (++at_; at_ < text_.size(); ++at_) {
            char c = text_[at_];
            if (c == '"') {
                ++at_;
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20) return fail("a line break in a string");
            if (c == '\\') {
                if (++at_ >= text_.size()) break;
                switch (text_[at_]) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case '"': case '\\': case '/': c = text_[at_]; break;
                default: return fail("an escape that a theme does not have");
                }
            }
            out += c;
        }
        return fail("a string without its end");
    }

    std::string_view text_;
    std::string &error_;
    std::size_t at_ = 0;
};

std::optional<Color> color_of(std::string_view s) {
    if ((s.size() != 7 && s.size() != 9) || s[0] != '#') return std::nullopt;
    std::uint32_t v = 0;
    auto [stop, problem] = std::from_chars(s.data() + 1, s.data() + s.size(), v, 16);
    if (problem != std::errc{} || stop != s.data() + s.size()) return std::nullopt;
    return color_hex(s.size() == 7 ? v << 8 | 0xFF : v);
}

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
            if (auto c = color_of(j.string)) {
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
            const Json *image = slice ? slice->get("image") : nullptr;
            const Json *insets = slice ? slice->get("insets") : nullptr;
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
    "text": "#ffffff", "text_dim": "#8c90a0", "text_off": "#82848c", "text_soft": "#a0a5b4",
    "accent": "#6e8cdc", "accent_soft": "#6e8cdc6e", "accent_faint": "#6e8cdc3c", "accent_off": "#505464",
    "selected": "#506ebe", "on_accent": "#ffffff", "ring": "#8cb4ff",
    "panel": "#20222ceb", "panel_solid": "#20222c", "header": "#181a22", "popup": "#1e202afa", "line": "#454b61", "edge": "#7a829e",
    "fill": "#3e445c", "fill_hover": "#545c78", "fill_held": "#242630", "fill_off": "#34363e",
    "track": "#34384a", "knob": "#ebeef5", "knob_hover": "#ffffff",
    "input": "#181a22", "input_focus": "#1e212c", "input_off": "#282a32",
    "good": "#6ec88c", "bad": "#e65a5a", "hover": "#ffffff14", "bar": "#ffffff78", "bar_hover": "#ffffffb4", "bar_track": "#ffffff19",
    "tab": "#282b38", "shade": "#00000078"
}})";
constexpr std::string_view light_vars = R"({"vars": {
    "text": "#1c1e26", "text_dim": "#7a7f90", "text_off": "#9a9ea8", "text_soft": "#5a5f70",
    "accent": "#4a6fd4", "accent_soft": "#4a6fd46e", "accent_faint": "#4a6fd43c", "accent_off": "#b4bac8",
    "selected": "#4a6fd4", "on_accent": "#ffffff", "ring": "#2f5fd0",
    "panel": "#f4f5f8f5", "panel_solid": "#f4f5f8", "header": "#e2e5ec", "popup": "#fcfcfefc", "line": "#b9bfcc", "edge": "#7f879a",
    "fill": "#dfe3ec", "fill_hover": "#cfd5e2", "fill_held": "#bcc4d4", "fill_off": "#ebedf1",
    "track": "#ccd1dc", "knob": "#ffffff", "knob_hover": "#f4f8ff",
    "input": "#ffffff", "input_focus": "#ffffff", "input_off": "#eceef2",
    "good": "#3fa866", "bad": "#d23c3c", "hover": "#0000000f", "bar": "#00000064", "bar_hover": "#00000096", "bar_track": "#00000014",
    "tab": "#f4f5f8", "shade": "#00000050"
}})";
constexpr std::string_view widget_rules = R"({"rules": {
    "*": {"text_color": "$text"},
    "*:disabled": {"text_color": "$text_off"},
    "*::focus_ring": {"border_color": "$ring", "border_width": 2},
    "Flex": {"gap": 4}, "Grid": {"gap": 4},
    "Panel": {"background": "$panel", "radius": 6, "border_color": "$line", "border_width": 1},
    "Button": {"background": "$fill", "radius": 4, "padding": [12, 6], "border_color": "$edge", "border_width": 1},
    "Button:hover": {"background": "$fill_hover"},
    "Button:held": {"background": "$fill_held"},
    "Button:checked": {"background": "$selected", "text_color": "$on_accent"},
    "Button:disabled": {"background": "$fill_off", "text_color": "$text_off", "border_color": "$line"},
    "Button.primary": {"background": "$accent", "text_color": "$on_accent", "border_color": "$ring"},
    "Button.primary:hover": {"background": "$ring"},
    "Button.primary:held": {"background": "$selected"},
    "Button.flat": {"background": null, "border_width": 0},
    "Button.flat:hover": {"background": "$hover"},
    "Checkbox": {"gap": 8},
    "Checkbox::box": {"background": "$input", "radius": 3, "border_color": "$edge", "border_width": 1},
    "Checkbox:hover::box": {"background": "$fill_hover"},
    "Checkbox:checked::box": {"background": "$accent", "border_color": "$ring"},
    "Checkbox:disabled::box": {"background": "$fill_off", "border_color": "$line"},
    "Checkbox::mark": {"border_color": "$on_accent"},
    "Checkbox:disabled::mark": {"border_color": "$text_off"},
    "RadioButton": {"gap": 8},
    "RadioButton::ring": {"background": "$input", "border_color": "$edge", "border_width": 1},
    "RadioButton:hover::ring": {"background": "$fill_hover"},
    "RadioButton:checked::ring": {"background": "$accent", "border_color": "$ring"},
    "RadioButton:disabled::ring": {"background": "$fill_off", "border_color": "$line"},
    "RadioButton::dot": {"background": "$on_accent"},
    "Toggle": {"gap": 8, "ease": 0.12},
    "Toggle::track": {"background": "$track", "border_color": "$edge", "border_width": 1},
    "Toggle:checked::track": {"background": "$accent", "border_color": "$ring"},
    "Toggle:disabled::track": {"border_color": "$line"},
    "Toggle:checked:disabled::track": {"background": "$accent_off", "border_color": "$line"},
    "Toggle::knob": {"background": "$knob"},
    "Toggle:hover::knob": {"background": "$knob_hover"},
    "Toggle:disabled::knob": {"background": "$text_off"},
    "Slider": {"thickness": 20, "track_height": 6},
    "Slider::track": {"background": "$track", "border_color": "$edge", "border_width": 1},
    "Slider::fill": {"background": "$accent"},
    "Slider:disabled::track": {"border_color": "$line"},
    "Slider:disabled::fill": {"background": "$accent_off"},
    "Slider::knob": {"background": "$knob", "border_color": "$edge", "border_width": 1},
    "Slider:hover::knob": {"background": "$knob_hover"},
    "Slider:disabled::knob": {"background": "$text_off"},
    "ProgressBar": {"thickness": 12, "radius": 3, "background": "$track", "border_color": "$edge", "border_width": 1},
    "ProgressBar::fill": {"background": "$good"},
    "Scroll": {"bar_width": 6, "bar_gap": 6},
    "Scroll::bar": {"background": "$bar"},
    "Scroll:hover::bar": {"background": "$bar_hover"},
    "Scroll::track": {"background": "$bar_track"},
    "ListView": {"background": "$input", "padding": 1, "border_color": "$edge", "border_width": 1},
    "ListRow": {"padding": [6, 0]},
    "ListRow:hover": {"background": "$hover"},
    "ListRow:selected": {"background": "$selected", "text_color": "$on_accent"},
    "ListRow:current": {"border_color": "$ring", "border_width": 1},
    "TreeView": {"indent": 16},
    "TextInput": {"background": "$input", "radius": 4, "padding": [8, 6], "border_color": "$edge", "border_width": 1},
    "TextInput:focus": {"background": "$input_focus", "border_color": "$accent"},
    "TextInput:disabled": {"background": "$input_off", "border_color": "$line"},
    "TextInput:invalid": {"border_color": "$bad"},
    "TextInput::placeholder": {"text_color": "$text_dim"},
    "TextInput::selection": {"background": "$accent_soft"},
    "TextInput::caret": {"border_color": "$text"},
    "SpinBox": {"background": "$input", "radius": 4, "padding": [8, 6], "repeat_delay": 0.4, "repeat_interval": 0.06,
                "border_color": "$edge", "border_width": 1},
    "SpinBox:disabled": {"border_color": "$line"},
    "SpinBox:focus": {"border_color": "$accent"},
    "SpinBox::button": {"background": "$fill", "radius": 3},
    "SpinBox:hover::button": {"background": "$fill_hover"},
    "SpinBox:held::button": {"background": "$fill_held"},
    "SpinBox:disabled::button": {"background": "$fill_off"},
    "SpinBox::sign": {"border_color": "$text"},
    "SpinBox:disabled::sign": {"border_color": "$text_off"},
    "Dropdown": {"background": "$fill", "radius": 4, "padding": [10, 6], "border_color": "$edge", "border_width": 1},
    "Dropdown:hover": {"background": "$fill_hover"},
    "Dropdown:held": {"background": "$fill_held"},
    "Dropdown:disabled": {"background": "$fill_off", "border_color": "$line"},
    "Dropdown::marker": {"background": "$text_soft"},
    "MenuBar": {"background": "$header", "text_size": 14, "padding": [4, 0]},
    "MenuTitle": {"background": null, "radius": 4, "padding": [10, 5]},
    "MenuTitle:hover": {"background": "$fill"},
    "MenuTitle:checked": {"background": "$fill_hover"},
    "MenuPanel": {"background": "$popup", "radius": 6, "padding": 4, "border_color": "$edge", "border_width": 1},
    "MenuItem": {"radius": 4, "padding": [8, 4], "text_size": 14, "gap": 8},
    "MenuItem:current": {"background": "$selected", "text_color": "$on_accent"},
    "MenuItem::shortcut": {"text_color": "$text_dim"},
    "MenuItem:current::shortcut": {"text_color": "$on_accent"},
    "MenuSeparator": {"background": "$line", "thickness": 9},
    "Tooltip": {"background": "$popup", "text_size": 14, "radius": 4, "padding": [8, 5], "border_color": "$edge",
                "border_width": 1, "delay": 0.6},
    "Split": {"thickness": 5},
    "Split::divider": {"background": "$line"},
    "Split:hover::divider": {"background": "$accent_soft"},
    "Split:held::divider": {"background": "$accent"},
    "Tabs": {"background": "$panel_solid", "tab_height": 28, "border_color": "$line", "border_width": 1},
    "Tabs::strip": {"background": "$header"},
    "Tabs::tab": {"radius": 5, "text_size": 13, "text_color": "$text_soft"},
    "Tabs:hover::tab": {"background": "$hover"},
    "Tabs:selected::tab": {"background": "$tab", "text_color": "$text", "border_color": "$line", "border_width": 1},
    "TabPage": {"padding": 8},
    "DockStack": {"background": "$panel_solid", "tab_height": 28, "border_color": "$line", "border_width": 1},
    "DockStack:floating": {"radius": 5, "border_color": "$edge", "border_width": 1},
    "DockStack::strip": {"background": "$header"},
    "DockStack::tab": {"radius": 5, "text_size": 13, "text_color": "$text_soft"},
    "DockStack:hover::tab": {"background": "$hover"},
    "DockStack:selected::tab": {"background": "$tab", "text_color": "$text", "border_color": "$line", "border_width": 1},
    "DockTarget": {"background": "$accent_soft", "border_color": "$accent", "border_width": 2, "radius": 4},
    "ColorSwatch": {"radius": 3, "border_color": "$edge", "border_width": 1, "thickness": 24},
    "Canvas": {"background": "$header"},
    "Dialog": {"background": "$panel_solid", "radius": 8, "padding": 16, "gap": 12, "border_color": "$edge", "border_width": 1},
    "Shade": {"background": "$shade"},
    "Heading": {"text_size": 20}
}})";

}  // namespace

void declare_widget_styles(Styles &s) {
    for (std::string_view name : {"thickness", "track_height", "tab_height", "indent"}) s.declare_value(name, StyleKind::length);
    for (std::string_view name : {"ease", "delay", "repeat_delay", "repeat_interval"})
        s.declare_value(name, StyleKind::length, false);
    for (std::string_view name : {"box", "mark", "ring", "dot", "track", "knob", "fill", "bar", "placeholder", "selection",
                                  "caret", "button", "sign", "marker", "shortcut", "divider", "strip", "tab"})
        s.declare_part(name);
    for (std::string_view name : {"checked", "selected", "current", "invalid", "floating"}) s.declare_state(name);
    for (std::string_view name :
         {"Flex", "Grid", "Panel", "Label", "Button", "Checkbox", "RadioButton", "Toggle", "Slider", "ProgressBar", "Scroll",
          "ListRow", "TextInput", "SpinBox", "Dropdown", "MenuBar", "MenuTitle", "MenuPanel", "MenuItem", "MenuSeparator",
          "Tooltip", "Split", "Tabs", "TabPage", "DockStack", "DockTarget", "ColorSwatch", "Canvas", "Picture", "Dialog", "Shade"})
        s.declare_type(name);
    s.declare_type("Heading", s.find("Label"));
    s.declare_type("ListView", s.find("Scroll"));
    s.declare_type("TreeView", s.find("ListView"));
}

ThemeRef parse_theme(const StylesRef &styles, std::string_view json, std::string &error, const Theme *base,
                     ThemeImages *images) {
    error.clear();
    Json root;
    if (!styles || !JsonReader(json, error).read(root)) return nullptr;
    ThemeBuilder builder(styles);
    if (base && !builder.extend(*base)) {
        error = "the base theme is of other styles";
        return nullptr;
    }
    if (!Loader{*styles, images, error}.load(root, builder)) return nullptr;
    return builder.build();
}

ThemeRef default_theme(const StylesRef &styles, ThemeKind kind) {
    declare_widget_styles(*styles);
    std::string error;
    ThemeRef rules = parse_theme(styles, widget_rules, error);
    return rules ? parse_theme(styles, kind == ThemeKind::light ? light_vars : dark_vars, error, rules.get()) : nullptr;
}

}  // namespace finlet
