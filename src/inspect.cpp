#include "finlet/inspect.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <string_view>

namespace finlet {

namespace {

Control *innermost(Control &c, Vec2 p) {
    if (!c.visible()) return nullptr;
    const Vec2 own = c.from_window(p);
    const basic::Vec2 at = as<basic::Vec2>(own);
    const basic::Rect r = as<basic::Rect>(c.rect());
    const bool inside = at.x >= 0.0f && at.y >= 0.0f && at.x < r.w && at.y < r.h;
    if (!inside && c.clips()) return nullptr;
    Vector<Control *> kids(c.children().begin(), c.children().end());
    std::stable_sort(kids.begin(), kids.end(), [](const Control *a, const Control *b) { return a->z() < b->z(); });
    for (std::size_t i = kids.size(); i-- > 0;)
        if (Control *found = innermost(*kids[i], p)) return found;
    return inside ? &c : nullptr;
}

void add(std::string &out, float v) {
    char text[32];
    v = std::abs(v) < 0.005f ? 0.0f : v;
    const auto end = std::to_chars(text, text + sizeof text, v, std::chars_format::fixed, 2);
    std::string_view s(text, static_cast<std::size_t>(end.ptr - text));
    while (s.ends_with('0')) s.remove_suffix(1);
    if (s.ends_with('.')) s.remove_suffix(1);
    out += s;
}

void add(std::string &out, std::initializer_list<float> all) {
    const char *between = "";
    for (float v : all) {
        out += between;
        add(out, v);
        between = " ";
    }
}

void add(std::string &out, const Styles &names, const StyleValue &value) {
    if (const float *v = std::get_if<float>(&value)) {
        add(out, *v);
    } else if (const Vec2 *pair = std::get_if<Vec2>(&value)) {
        const basic::Vec2 b = as<basic::Vec2>(*pair);
        add(out, {b.x, b.y});
    } else if (const Edges *e = std::get_if<Edges>(&value)) {
        add(out, {static_cast<float>(e->left), static_cast<float>(e->top), static_cast<float>(e->right),
                  static_cast<float>(e->bottom)});
    } else if (const Color *c = std::get_if<Color>(&value)) {
        const basic::Color b = as<basic::Color>(*c);
        const std::uint32_t rgba = std::uint32_t{b.r} << 24 | std::uint32_t{b.g} << 16 | std::uint32_t{b.b} << 8 | b.a;
        static constexpr char digits[] = "0123456789abcdef";
        out += '#';
        for (int i = 0; i < 8; ++i)
            if (i < 6 || (rgba & 255u) != 255u) out += digits[rgba >> (28 - 4 * i) & 15u];
    } else if (const Gradient *g = std::get_if<Gradient>(&value)) {
        for (std::size_t i = 0; i < g->count; ++i) {
            if (i > 0) out += " to ";
            add(out, names, StyleValue(g->colors[i]));
        }
    } else if (const Shadow *s = std::get_if<Shadow>(&value)) {
        const basic::Vec2 by = as<basic::Vec2>(s->offset);
        add(out, {by.x, by.y, s->blur, s->spread});
        out += ' ';
        add(out, names, StyleValue(s->color));
    } else if (std::holds_alternative<NineSlice>(value)) {
        out += "a picture";
    } else if (const FontRef *f = std::get_if<FontRef>(&value)) {
        if (!f->family.none()) out += names.text(f->family);
        else out += f->program != 0 ? "font " + std::to_string(f->program) : "the default font";
    } else {
        out += "none";
    }
}

}  // namespace

Control *control_at(const Router &router, WindowId window, Vec2 p, std::int32_t below) {
    const Vector<Control *> all = router.roots(window);
    for (std::size_t i = all.size(); i-- > 0;) {
        if (all[i]->z() >= below) continue;
        Control *found = innermost(*all[i], p);
        // (An empty layer over the window, such as the one that places a toast, is not what is seen.)
        if (found && (found != all[i] || found->takes_pointer())) return found;
    }
    return nullptr;
}

std::string selector_of(const Control &control) {
    Selector s;
    s.type = control.type();
    s.classes.assign(control.classes().begin(), control.classes().end());
    s.states = control.states();
    const Vector<char> text = control.tree().styles()->selector_text(s);
    return {text.begin(), text.end()};
}

std::string style_text(const Control &control) {
    const Styles &names = *control.tree().styles();
    std::string out;
    for (const StyleSource &s : control.explain_style()) {
        if (!s.part.none()) (out += names.text(s.part)) += "::";
        (out += names.text(s.name)) += '\t';
        if (s.result.value) add(out, names, *s.result.value);
        else out += s.result.status == StyleStatus::no_variable ? "no such variable" : "not of its kind";
        out += '\t';
        if (s.from != &control) {
            out += "from ";
            out += s.from->type().none() ? std::string_view("*") : names.text(s.from->type());
            out += ": ";
        }
        if (s.rule) {
            const Vector<char> rule = names.selector_text(s.rule->selector);
            out.append(rule.begin(), rule.end());
            if (!s.variable.none()) (out += " $") += names.text(s.variable);
        } else {
            out += "own";
        }
        out += '\n';
    }
    return out;
}

}  // namespace finlet
