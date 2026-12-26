#include "finlet/style.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <tuple>
#include <utility>

#include "finlet/control.hpp"

namespace finlet {

namespace {

bool finite(float v) noexcept { return std::isfinite(v) && std::fabs(v) <= max_length; }
bool length(float v) noexcept { return finite(v) && v >= 0.0f; }

bool letter(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool digit(char c) noexcept { return c >= '0' && c <= '9'; }
bool space(char c) noexcept { return c == ' ' || (c >= '\t' && c <= '\r'); }

bool same(Edges a, Edges b) noexcept {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}
bool same(const NineSlice &a, const NineSlice &b) noexcept {
    return a.texture == b.texture && equal(a.size, b.size) && same(a.insets, b.insets) && equal(a.uv0, b.uv0) &&
           equal(a.uv1, b.uv1);
}

bool lengths(basic::Edges e) noexcept {
    return length(e.left) && length(e.top) && length(e.right) && length(e.bottom);
}
basic::Edges basic_edges(Edges e) noexcept { return edges<basic::Edges>(float(e.left), float(e.top), float(e.right), float(e.bottom)); }

template <class C>
bool good_color(const C &c) noexcept {
    if constexpr (std::is_floating_point_v<field_t<decltype(c.r)>>)
        return std::isfinite(c.r) && std::isfinite(c.g) && std::isfinite(c.b) && std::isfinite(c.a);
    else
        return true;
}

bool good_gradient(const Gradient &g) noexcept {
    const auto from = as<basic::Vec2>(g.from), to = as<basic::Vec2>(g.to);
    if (!finite(from.x) || !finite(from.y) || !finite(to.x) || !finite(to.y) || equal(from, to)) return false;
    if (g.count < 2 || g.count > Gradient::most) return false;
    for (std::size_t i = 0; i < g.count; ++i)
        if (!good_color(g.colors[i]) || !(g.at[i] >= (i > 0 ? g.at[i - 1] : 0.0f)) || !(g.at[i] <= 1.0f)) return false;
    return true;
}
bool good_shadow(const Shadow &s) noexcept {
    const auto by = as<basic::Vec2>(s.offset);
    return finite(by.x) && finite(by.y) && length(s.blur) && finite(s.spread) && good_color(s.color);
}
bool same(const Color &a, const Color &b) noexcept { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
bool same(const Gradient &a, const Gradient &b) noexcept {
    if (a.count != b.count || !equal(a.from, b.from) || !equal(a.to, b.to)) return false;
    for (std::size_t i = 0; i < a.count; ++i)
        if (!same(a.colors[i], b.colors[i]) || a.at[i] != b.at[i]) return false;
    return true;
}
bool same(const Shadow &a, const Shadow &b) noexcept {
    return equal(a.offset, b.offset) && a.blur == b.blur && a.spread == b.spread && same(a.color, b.color);
}

/* The way from one value to another. (Nothing is the other one, wholly see-through.) */
float mixed(float a, float b, float k) noexcept { return a + (b - a) * k; }
Vec2 mixed(Vec2 a_, Vec2 b_, float k) noexcept {
    const auto a = as<basic::Vec2>(a_), b = as<basic::Vec2>(b_);
    return vec2(mixed(a.x, b.x, k), mixed(a.y, b.y, k));
}
Color mixed(const Color &from, const Color &to, float k) noexcept {
    auto a = as<basic::Color>(from), b = as<basic::Color>(to);
    if (a.a == 0) a = {b.r, b.g, b.b, 0};
    if (b.a == 0) b = {a.r, a.g, a.b, 0};
    const auto mix = [k](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(std::lround(mixed(static_cast<float>(x), static_cast<float>(y), k)));
    };
    return rgba8(mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a));
}
Color without_alpha(const Color &c) noexcept {
    const auto b = as<basic::Color>(c);
    return rgba8(b.r, b.g, b.b, 0);
}
StyleValue unseen(const StyleValue &v) noexcept {
    if (const Color *c = std::get_if<Color>(&v)) return without_alpha(*c);
    if (const Gradient *g = std::get_if<Gradient>(&v)) {
        Gradient out = *g;
        for (Color &c : out.colors) c = without_alpha(c);
        return out;
    }
    if (const Shadow *s = std::get_if<Shadow>(&v)) {
        Shadow out = *s;
        out.color = without_alpha(s->color);
        return out;
    }
    return v;
}
Gradient evenly(const Color &c, const Gradient &like) noexcept {
    Gradient out = like;
    for (Color &one : out.colors) one = c;
    return out;
}
StyleValue mixed(const StyleValue &a, const StyleValue &b, float k) noexcept {
    if (std::holds_alternative<std::monostate>(a))
        return std::holds_alternative<std::monostate>(b) ? b : mixed(unseen(b), b, k);
    if (std::holds_alternative<std::monostate>(b)) return mixed(a, unseen(a), k);
    if (const float *x = std::get_if<float>(&a), *y = std::get_if<float>(&b); x && y) return mixed(*x, *y, k);
    if (const Shadow *x = std::get_if<Shadow>(&a), *y = std::get_if<Shadow>(&b); x && y)
        return Shadow{mixed(x->offset, y->offset, k), mixed(x->blur, y->blur, k), mixed(x->spread, y->spread, k),
                      mixed(x->color, y->color, k)};
    const Color *ca = std::get_if<Color>(&a), *cb = std::get_if<Color>(&b);
    if (ca && cb) return mixed(*ca, *cb, k);
    const Gradient *ga = std::get_if<Gradient>(&a), *gb = std::get_if<Gradient>(&b);
    if ((!ca && !ga) || (!cb && !gb) || (ga && gb && ga->count != gb->count)) return b;
    const Gradient x = ga ? *ga : evenly(*ca, *gb), y = gb ? *gb : evenly(*cb, *ga);
    Gradient out = y;
    out.from = mixed(x.from, y.from, k);
    out.to = mixed(x.to, y.to, k);
    for (std::size_t i = 0; i < y.count; ++i) {
        out.colors[i] = mixed(x.colors[i], y.colors[i], k);
        out.at[i] = mixed(x.at[i], y.at[i], k);
    }
    return out;
}

bool good_slice(const NineSlice &n) noexcept {
    const auto size = as<basic::Vec2>(n.size), uv0 = as<basic::Vec2>(n.uv0), uv1 = as<basic::Vec2>(n.uv1);
    const basic::Edges in = basic_edges(n.insets);
    return length(size.x) && length(size.y) && lengths(in) && in.left + in.right <= size.x &&
           in.top + in.bottom <= size.y && finite(uv0.x) && finite(uv0.y) && finite(uv1.x) && finite(uv1.y);
}

}  // namespace

bool equal(const StyleValue &a, const StyleValue &b) noexcept {
    if (a.index() != b.index()) return false;
    if (const auto *x = std::get_if<float>(&a)) return *x == *std::get_if<float>(&b);
    if (const auto *x = std::get_if<Vec2>(&a)) return equal(*x, *std::get_if<Vec2>(&b));
    if (const auto *x = std::get_if<Edges>(&a)) return same(*x, *std::get_if<Edges>(&b));
    if (const auto *x = std::get_if<Color>(&a)) return same(*x, *std::get_if<Color>(&b));
    if (const auto *x = std::get_if<Gradient>(&a)) return same(*x, *std::get_if<Gradient>(&b));
    if (const auto *x = std::get_if<Shadow>(&a)) return same(*x, *std::get_if<Shadow>(&b));
    if (const auto *x = std::get_if<NineSlice>(&a)) return same(*x, *std::get_if<NineSlice>(&b));
    if (const auto *x = std::get_if<FontRef>(&a)) return *x == *std::get_if<FontRef>(&b);
    return true;
}

Gradient gradient(std::span<const Color> colors, Vec2 from, Vec2 to, std::span<const float> at) noexcept {
    Gradient g;
    g.from = from;
    g.to = to;
    g.count = static_cast<std::uint8_t>(std::min(colors.size(), Gradient::most));
    for (std::size_t i = 0; i < g.count; ++i) {
        g.colors[i] = colors[i];
        g.at[i] = i < at.size() ? at[i] : g.count > 1 ? static_cast<float>(i) / static_cast<float>(g.count - 1) : 0.0f;
    }
    return g;
}

// ---- Styles ----

StylesRef make_styles() { return std::allocate_shared<Styles>(Allocator<Styles>{}); }

Styles::Styles() {
    names_.push_back({});   // none
    // (In the order of their numbers in namespace `style`.)
    declare_value("background", StyleKind::background);
    declare_value("border_color", StyleKind::color);
    declare_value("border_width", StyleKind::length, false);
    declare_value("radius", StyleKind::length, false);
    declare_value("padding", StyleKind::sides);
    declare_value("margin", StyleKind::sides);
    declare_value("gap", StyleKind::length);
    declare_value("text_color", StyleKind::color);
    declare_value("text_size", StyleKind::length);
    declare_value("font", StyleKind::font);
    declare_value("bar_width", StyleKind::length);
    declare_value("bar_gap", StyleKind::length);
    declare_part("focus_ring");
    declare_value("transition", StyleKind::length, false);
    declare_value("shadow", StyleKind::shadow);
    for (const char *s : {"hover", "held", "focus", "focus_visible", "disabled"}) declare_state(s);

    initials_.resize(style::font.id + 1);
    const Edges nothing = edges(0.0f, 0.0f, 0.0f, 0.0f);
    initials_[style::padding.id] = nothing;
    initials_[style::margin.id] = nothing;
    initials_[style::gap.id] = 0.0f;
    initials_[style::text_color.id] = rgba8(255, 255, 255);
    initials_[style::text_size.id] = 16.0f;
    initials_[style::font.id] = FontRef{};
}

const Styles::Name *Styles::get(StyleName name) const noexcept {
    return name.none() || name.id >= names_.size() ? nullptr : &names_[name.id];
}

std::string_view Styles::text(StyleName name) const noexcept {
    const Name *n = get(name);
    return n ? std::string_view(n->text.data(), n->text.size()) : std::string_view();
}

StyleName Styles::find(std::string_view text) const noexcept {
    const auto at = std::lower_bound(sorted_.begin(), sorted_.end(), text, [this](std::uint32_t id, std::string_view t) {
        return this->text(StyleName{id}) < t;
    });
    return at != sorted_.end() && this->text(StyleName{*at}) == text ? StyleName{*at} : StyleName{};
}

StyleName Styles::name(std::string_view text) {
    if (text.empty()) return {};
    if (const StyleName known = find(text); !known.none()) return known;
    const auto at = std::lower_bound(sorted_.begin(), sorted_.end(), text, [this](std::uint32_t id, std::string_view t) {
        return this->text(StyleName{id}) < t;
    });
    const StyleName made{static_cast<std::uint32_t>(names_.size())};
    Name n;
    n.text.assign(text.begin(), text.end());
    names_.push_back(std::move(n));
    sorted_.insert(at, made.id);
    return made;
}

bool Styles::is_identifier(std::string_view text) noexcept {
    return !text.empty() && letter(text.front()) &&
           std::all_of(text.begin(), text.end(), [](char c) { return letter(c) || digit(c) || c == '-'; });
}

Styles::Name *Styles::declarable(std::string_view text, StyleName &out) {
    if (!is_identifier(text)) return nullptr;
    out = name(text);
    return &names_[out.id];
}

StyleName Styles::declare_value(std::string_view text, StyleKind kind, bool layout) {
    StyleName id;
    Name *n = declarable(text, id);
    if (!n || (n->value && *n->value != kind)) return {};
    n->value = kind;
    n->layout = n->layout || (layout && kind != StyleKind::color && kind != StyleKind::background);
    return id;
}

StyleName Styles::declare_part(std::string_view text) {
    StyleName id;
    Name *n = declarable(text, id);
    if (!n) return {};
    n->part = true;
    return id;
}

StateMask Styles::declare_state(std::string_view text) {
    StyleName id;
    Name *n = declarable(text, id);
    if (!n) return state::none;
    if (n->state == state::none) {
        if (states_.size() >= 64) return state::none;
        n->state = StateMask{1} << states_.size();
        states_.push_back(id);
    }
    return n->state;
}

StyleName Styles::declare_type(std::string_view text, StyleName base) {
    if (text.find('-') != std::string_view::npos || (!base.none() && !is_type(base))) return {};
    StyleName id;
    Name *n = declarable(text, id);
    if (!n || (n->type && !(n->base == base)) || id == base) return {};
    n->type = true;
    n->base = base;
    return id;
}

std::optional<StyleKind> Styles::value_kind(StyleName value) const noexcept {
    const Name *n = get(value);
    return n ? n->value : std::nullopt;
}
bool Styles::affects_layout(StyleName value) const noexcept {
    const Name *n = get(value);
    return n && n->layout;
}
bool Styles::is_part(StyleName name) const noexcept {
    const Name *n = get(name);
    return n && n->part;
}
bool Styles::is_type(StyleName name) const noexcept {
    const Name *n = get(name);
    return n && n->type;
}
StyleName Styles::base(StyleName type) const noexcept {
    const Name *n = get(type);
    return n ? n->base : StyleName{};
}
StateMask Styles::state(StyleName name) const noexcept {
    const Name *n = get(name);
    return n ? n->state : state::none;
}
StyleName Styles::state_name(StateMask one) const noexcept {
    const auto bit = static_cast<std::size_t>(std::countr_zero(one));
    return std::has_single_bit(one) && bit < states_.size() ? states_[bit] : StyleName{};
}

StyleError Styles::parse(std::string_view s, Selector &out) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    if (s.empty()) return StyleError::bad_selector;
    // The names up to the next '.' or ':', which start with a letter.
    const auto take = [&s] {
        const std::string_view word = s.substr(0, std::min(s.find_first_of(".:"), s.size()));
        s.remove_prefix(word.size());
        return word;
    };
    Selector found;
    const std::string_view type = take();
    if (!type.empty() && type != "*") {
        if (!is_identifier(type) || type.find('-') != std::string_view::npos) return StyleError::bad_selector;
        found.type = name(type);
    }
    while (!s.empty()) {
        const bool is_class = s.front() == '.', part = s.starts_with("::");
        s.remove_prefix(part ? 2 : 1);
        const std::string_view word = take();
        if (!is_identifier(word)) return StyleError::bad_selector;
        if (is_class) {
            found.classes.push_back(name(word));
        } else if (part) {
            if (!found.part.none()) return StyleError::two_parts;
            found.part = find(word);
            if (!is_part(found.part)) return StyleError::unknown_part;
        } else {
            const StateMask one = state(find(word));
            if (one == state::none) return StyleError::unknown_state;
            found.states |= one;
        }
    }
    auto &classes = found.classes;
    std::sort(classes.begin(), classes.end(), [](StyleName a, StyleName b) { return a.id < b.id; });
    classes.erase(std::unique(classes.begin(), classes.end()), classes.end());
    out = std::move(found);
    return StyleError::none;
}

Vector<char> Styles::selector_text(const Selector &s) const {
    Vector<char> out;
    const auto add = [&out](std::string_view t) { out.insert(out.end(), t.begin(), t.end()); };
    add(s.type.none() ? std::string_view("*") : text(s.type));
    for (StyleName c : s.classes) {
        add(".");
        add(text(c));
    }
    for (StateMask left = s.states; left != 0; left &= left - 1) {
        add(":");
        add(text(state_name(left & (~left + 1))));
    }
    if (!s.part.none()) {
        add("::");
        add(text(s.part));
    }
    return out;
}

std::optional<StyleValue> Styles::checked(StyleKind kind, const StyleValue &v) {
    const float *number = std::get_if<float>(&v);
    const Vec2 *pair = std::get_if<Vec2>(&v);
    bool good = false;
    switch (kind) {
    case StyleKind::number: good = number && finite(*number); break;
    case StyleKind::length: good = number && length(*number); break;
    case StyleKind::pair: good = pair && finite(as<basic::Vec2>(*pair).x) && finite(as<basic::Vec2>(*pair).y); break;
    case StyleKind::sides: {
        basic::Edges e;
        if (number) {
            e = {*number, *number, *number, *number};
        } else if (pair) {
            const auto p = as<basic::Vec2>(*pair);
            e = {p.x, p.y, p.x, p.y};
        } else if (const Edges *all = std::get_if<Edges>(&v)) {
            e = basic_edges(*all);
        } else {
            return std::nullopt;
        }
        if (!lengths(e)) return std::nullopt;
        return StyleValue(edges(e.left, e.top, e.right, e.bottom));
    }
    case StyleKind::background:
        if (std::holds_alternative<std::monostate>(v)) return v;
        if (const NineSlice *n = std::get_if<NineSlice>(&v)) {
            good = good_slice(*n);
            break;
        }
        if (const Gradient *g = std::get_if<Gradient>(&v)) {
            good = good_gradient(*g);
            break;
        }
        [[fallthrough]];
    case StyleKind::color: {
        const Color *c = std::get_if<Color>(&v);
        good = c && good_color(*c);
        break;
    }
    case StyleKind::font: good = std::holds_alternative<FontRef>(v); break;
    case StyleKind::shadow: {
        const Shadow *s = std::get_if<Shadow>(&v);
        good = std::holds_alternative<std::monostate>(v) || (s && good_shadow(*s));
        break;
    }
    }
    if (!good) return std::nullopt;
    return v;
}

const StyleValue *Styles::initial(StyleName value) const noexcept {
    if (value.id < style::padding.id || value.id > style::font.id) return nullptr;
    return &initials_[value.id];
}

bool Styles::inherited(StyleName value) noexcept {
    return value == style::text_color || value == style::text_size || value == style::font;
}

// ---- Theme ----

Theme::Theme(Key, StylesRef styles, Vector<Rule> rules, Vector<Variable> variables)
    : styles_(std::move(styles)), rules_(std::move(rules)), variables_(std::move(variables)) {
    for (const Variable &v : variables_) sides_.push_back(Styles::checked(StyleKind::sides, v.value));
    for (std::uint32_t r = 0; r < rules_.size(); ++r) {
        const Selector &s = rules_[r].selector;
        for (std::uint32_t i = 0; i < rules_[r].settings.size(); ++i) {
            const StyleName name = rules_[r].settings[i].name;
            index_.push_back({s.part, name, std::popcount(s.states), s.classes.size(), r, i});
            if (styles_->affects_layout(name)) layout_states_ |= s.states;
        }
    }
    const auto order = [](const Entry &e) {
        return std::tuple(e.part.id, e.name.id, -e.states, ~e.classes, ~e.rule);
    };
    std::sort(index_.begin(), index_.end(), [&](const Entry &a, const Entry &b) { return order(a) < order(b); });
}

const Theme::Setting *Theme::match(StyleName type, std::span<const StyleName> classes, StateMask states,
                                   StyleName part, StyleName name, StateMask &relevant) const noexcept {
    const auto key = [](StyleName p, StyleName n) { return std::uint64_t{p.id} << 32 | n.id; };
    const std::uint64_t wanted = key(part, name);
    auto at = std::lower_bound(index_.begin(), index_.end(), wanted,
                               [&](const Entry &e, std::uint64_t k) { return key(e.part, e.name) < k; });
    const Entry *best = nullptr;
    std::uint32_t best_distance = 0;
    for (; at != index_.end() && key(at->part, at->name) == wanted; ++at) {
        // (Sorted: the ones after a match of more states or classes cannot beat it.)
        if (best && (at->states != best->states || at->classes != best->classes)) break;
        const Selector &s = rules_[at->rule].selector;
        std::uint32_t distance = 0;
        if (s.type.none()) {
            distance = ~std::uint32_t{0};
        } else {
            StyleName t = type;
            for (; !t.none() && !(t == s.type); t = styles_->base(t)) ++distance;
            if (t.none()) continue;
        }
        if (!std::all_of(s.classes.begin(), s.classes.end(), [&](StyleName c) {
                return std::find(classes.begin(), classes.end(), c) != classes.end();
            }))
            continue;
        relevant |= s.states;
        if ((s.states & states) != s.states) continue;
        if (best && distance >= best_distance) continue;
        best = &*at;
        best_distance = distance;
    }
    return best ? &rules_[best->rule].settings[best->setting] : nullptr;
}

const Theme::Variable *Theme::variable(StyleName name) const noexcept {
    for (const Variable &v : variables_)
        if (v.name == name) return &v;
    return nullptr;
}

const StyleValue *Theme::value_of(const Variable &v, StyleKind kind) const noexcept {
    if (kind == StyleKind::sides) {
        const auto &s = sides_[static_cast<std::size_t>(&v - variables_.data())];
        return s ? &*s : nullptr;
    }
    return Styles::checked(kind, v.value) ? &v.value : nullptr;
}

// ---- ThemeBuilder ----

void ThemeBuilder::put(const Selector &selector, const Theme::Setting &setting) {
    auto rule = std::find_if(rules_.begin(), rules_.end(), [&](const Theme::Rule &r) { return r.selector == selector; });
    if (rule == rules_.end()) {
        rules_.push_back({selector, {}});
        rule = rules_.end() - 1;
    }
    for (Theme::Setting &s : rule->settings) {
        if (!(s.name == setting.name)) continue;
        s = setting;
        return;
    }
    rule->settings.push_back(setting);
}

void ThemeBuilder::put(const Theme::Variable &variable) {
    for (Theme::Variable &v : variables_) {
        if (!(v.name == variable.name)) continue;
        v = variable;
        return;
    }
    variables_.push_back(variable);
}

bool ThemeBuilder::extend(const Theme &base) {
    if (base.styles() != styles_) return false;
    for (const Theme::Rule &r : base.rules())
        for (const Theme::Setting &s : r.settings) put(r.selector, s);
    for (const Theme::Variable &v : base.variables()) put(v);
    return true;
}

StyleError ThemeBuilder::add(std::string_view selector, std::string_view name, StyleName variable,
                             const StyleValue *value) {
    Selector s;
    if (const StyleError e = styles_->parse(selector, s); e != StyleError::none) return e;
    Theme::Setting setting{styles_->find(name), variable, {}};
    const std::optional<StyleKind> kind = styles_->value_kind(setting.name);
    if (!kind) return StyleError::unknown_value;
    if (value) {
        const std::optional<StyleValue> kept = Styles::checked(*kind, *value);
        if (!kept) return StyleError::bad_value;
        setting.value = *kept;
    }
    put(s, setting);
    return StyleError::none;
}

StyleError ThemeBuilder::set(std::string_view selector, std::string_view name, const StyleValue &value) {
    return add(selector, name, {}, &value);
}

StyleError ThemeBuilder::set_variable(std::string_view selector, std::string_view name, std::string_view variable) {
    if (!Styles::is_identifier(variable)) return StyleError::bad_name;
    return add(selector, name, styles_->name(variable), nullptr);
}

StyleError ThemeBuilder::variable(std::string_view name, const StyleValue &value) {
    if (!Styles::is_identifier(name)) return StyleError::bad_name;
    put({styles_->name(name), value});
    return StyleError::none;
}

ThemeRef ThemeBuilder::build() const {
    return std::allocate_shared<Theme>(Allocator<Theme>{}, Theme::Key{}, styles_, rules_, variables_);
}

// ---- a control's styles ----

/* The themes in effect for a control: from itself out, and the tree's default last. */
struct Control::Themes {
    const Control *at;
    const Theme *last;
    explicit Themes(const Control &c) noexcept : at(&c), last(c.tree_.default_theme_.get()) {}
    const Theme *next() noexcept {
        while (at) {
            const Theme *t = at->theme_.get();
            at = at->style_up();
            if (t) return t;
        }
        return std::exchange(last, nullptr);
    }
};

/* The control it takes inherited values and outer themes from. */
const Control *Control::style_up() const noexcept { return parent_ ? parent_ : tree_.get(style_from_); }

/* A root styled as a control inside itself, or inside a root styled as one inside this,
   would have no end: the last link made is dropped. False when it was. */
bool Control::end_style_loop() noexcept {
    Control &top = root();
    for (const Control *c = &top; (c = tree_.get(c->style_from_)) != nullptr;) {
        while (c->parent_) c = c->parent_;
        if (c != &top) continue;
        top.style_from_ = {};
        return false;
    }
    return true;
}

/* What the themes give, kept for the states it depends on. */
const Control::Kept &Control::keep(StyleName name, StyleName part, StateMask states) const {
    if (kept_rev_ != tree_.style_rev_) {
        kept_.clear();
        kept_rev_ = tree_.style_rev_;
    }
    for (const Kept &k : kept_)
        if (k.name == name && k.part == part && k.states == (states & k.relevant)) return k;

    Kept k{name, part, state::none, state::none, false, {}};
    const Styles &names = *tree_.styles_;
    Themes themes(*this);
    const Theme::Setting *found = nullptr;
    const Theme *t = themes.next();
    for (; t; t = themes.next())
        if ((found = t->match(type_, classes_, states, part, name, k.relevant))) break;
    k.states = states & k.relevant;
    if (!found) {
        if (part.none()) {
            k.inherits = Styles::inherited(name);
            if (const StyleValue *v = names.initial(name)) k.result = {StyleStatus::found, v, {}};
        }
    } else if (found->variable.none()) {
        k.result = {StyleStatus::found, &found->value, {}};
    } else {
        k.result = {StyleStatus::no_variable, nullptr, found->variable};
        for (; t; t = themes.next()) {
            const Theme::Variable *v = t->variable(found->variable);
            if (!v) continue;
            const StyleValue *value = t->value_of(*v, *names.value_kind(name));
            if (value) k.result = {StyleStatus::found, value, {}};
            else k.result.status = StyleStatus::bad_variable;
            break;
        }
    }
    kept_.push_back(k);
    return kept_.back();
}

StyleResult Control::style(StyleName name, StyleName part, StateMask states) const {
    for (const Control *c = this;; states = c->states()) {
        if (part.none())
            if (const StyleValue *own = c->own_style(name)) return {StyleStatus::found, own, {}};
        const Kept &k = c->keep(name, part, states);
        const Control *up = k.inherits ? c->style_up() : nullptr;
        if (!up) return k.result;
        c = up;
    }
}

Vector<StyleSource> Control::explain_style() const {
    // What may be given: what any rule or control on the way up gives.
    Vector<StyleSource> all;
    const auto want = [&all](StyleName part, StyleName name) {
        if (std::none_of(all.begin(), all.end(), [&](const StyleSource &s) { return s.part == part && s.name == name; }))
            all.push_back({part, name, {}, nullptr, nullptr, {}});
    };
    Themes themes(*this);
    while (const Theme *t = themes.next())
        for (const Theme::Rule &r : t->rules())
            for (const Theme::Setting &s : r.settings) want(r.selector.part, s.name);
    for (const Control *c = this; c; c = c->style_up())
        for (const auto &[name, value] : c->own_) want({}, name);
    std::sort(all.begin(), all.end(), [](const StyleSource &a, const StyleSource &b) {
        return std::pair(a.part.id, a.name.id) < std::pair(b.part.id, b.name.id);
    });

    std::erase_if(all, [this](StyleSource &s) {
        s.result = style(s.name, s.part);
        for (const Control *c = this; c; c = Styles::inherited(s.name) && s.part.none() ? c->style_up() : nullptr) {
            s.from = c;
            if (s.part.none() && c->own_style(s.name)) return false;
            Themes from(*c);
            StateMask any = state::none;
            while (const Theme *t = from.next()) {
                const Theme::Setting *found = t->match(c->type_, c->classes_, c->states(), s.part, s.name, any);
                if (!found) continue;
                s.variable = found->variable;
                for (const Theme::Rule &r : t->rules())
                    if (!r.settings.empty() && !std::less<>()(found, r.settings.data()) &&
                        std::less<>()(found, r.settings.data() + r.settings.size()))
                        s.rule = &r;
                return false;
            }
        }
        return true;    // (nobody does)
    });
    return all;
}

const Control::Box &Control::box() const {
    const StateMask now = states();
    if (box_rev_ == tree_.style_rev_ && box_states_ == now) return box_;
    const auto sides = [&](StyleName name) {
        const Edges e = style(name).value_or<Edges>(edges(0.0f, 0.0f, 0.0f, 0.0f));
        return basic::Edges{static_cast<float>(e.left), static_cast<float>(e.top), static_cast<float>(e.right),
                            static_cast<float>(e.bottom)};
    };
    box_.padding = sides(style::padding);
    box_.margin = sides(style::margin);
    box_.gap = style(style::gap).value_or(0.0f);
    box_.gutter = style(style::bar_width).value_or(0.0f) + style(style::bar_gap).value_or(0.0f);
    box_rev_ = tree_.style_rev_;
    box_states_ = now;
    return box_;
}

const StyleValue *Control::own_style(StyleName name) const noexcept {
    for (const auto &[n, v] : own_)
        if (n == name) return &v;
    return nullptr;
}

bool Control::set_style(StyleName name, const StyleValue &value) {
    const std::optional<StyleKind> kind = tree_.styles_->value_kind(name);
    const std::optional<StyleValue> v = kind ? Styles::checked(*kind, value) : std::nullopt;
    if (!v) return false;
    const StyleResult now = style(name);
    const bool changes = !now || !equal(*now.value, *v);
    const auto own = std::find_if(own_.begin(), own_.end(), [&](const auto &o) { return o.first == name; });
    if (own != own_.end()) own->second = *v;
    else own_.push_back({name, *v});
    box_rev_ = 0;
    if (changes && tree_.styles_->affects_layout(name)) restyled();
    return true;
}

void Control::clear_style(StyleName name) {
    const auto own = std::find_if(own_.begin(), own_.end(), [&](const auto &o) { return o.first == name; });
    if (own == own_.end()) return;
    const StyleValue old = own->second;
    own_.erase(own);
    box_rev_ = 0;
    const StyleResult now = style(name);
    if (tree_.styles_->affects_layout(name) && (!now || !equal(*now.value, old))) restyled();
}

/* A value that the layout reads changed, here or for what is inside. */
void Control::restyled() noexcept {
    ++tree_.style_layout_;
    if (tree_.arranging_) forget_measures();
    mark_layout();
}

void Control::forget_measures() noexcept {
    min_pass_ = depends_pass_ = heights_pass_ = 0;
    for (Control *k : children_) k->forget_measures();
}

/* Which rules match changed. */
void Control::rematch() noexcept {
    ++tree_.style_rev_;
    restyled();
}

bool Control::set_theme(ThemeRef v) {
    if (v && v->styles() != tree_.styles_) return false;
    if (v == theme_) return true;
    theme_ = std::move(v);
    rematch();
    return true;
}

bool Control::set_type(StyleName v) {
    if (!v.none() && !tree_.styles_->is_type(v)) return false;
    if (v == type_) return true;
    type_ = v;
    rematch();
    return true;
}

bool Control::set_classes(std::span<const StyleName> v) {
    Vector<StyleName> once;
    for (StyleName c : v) {
        if (!Styles::is_identifier(tree_.styles_->text(c))) return false;
        if (std::find(once.begin(), once.end(), c) == once.end()) once.push_back(c);
    }
    if (once == classes_) return true;
    classes_ = std::move(once);
    rematch();
    return true;
}

bool Control::set_classes(std::string_view names) {
    Vector<StyleName> all;
    for (std::size_t i = 0; i < names.size();) {
        if (space(names[i])) {
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < names.size() && !space(names[end])) ++end;
        const std::string_view word = names.substr(i, end - i);
        if (!Styles::is_identifier(word)) return false;
        all.push_back(tree_.styles_->name(word));
        i = end;
    }
    return set_classes(std::span<const StyleName>(all));
}

bool Control::set_style_parent(ControlId v) {
    if (v == style_from_) return true;
    if (!v.none() && !tree_.get(v)) return false;
    const ControlId old = std::exchange(style_from_, v);
    if (!parent_ && !end_style_loop()) {
        style_from_ = old;
        return false;
    }
    if (!v.none()) tree_.style_links_ = true;
    if (!parent_) rematch();
    return true;
}

StateMask Control::states() const noexcept {
    return disabled_ ? (states_ & ~(state::hover | state::held)) | state::disabled : states_;
}

bool Control::set_state(StateMask which, bool on) {
    if (which & state::base) return false;
    assign_states(which, on ? which : state::none);
    return true;
}

void Control::set_disabled(bool v) {
    const StateMask old = states();
    disabled_ = v;
    states_changed(old);
}

void Control::assign_states(StateMask which, StateMask to) {
    const StateMask old = states();
    states_ = (states_ & ~which) | to;
    states_changed(old);
}

void Control::states_changed(StateMask old) {
    const StateMask changed = old ^ states();
    if (changed == state::none) return;
    // (Only what the user saw as it was. What comes before the next frame is one change, and one that
    // undoes the last goes back from where that is.)
    if (tree_.motion_ && drawn_ != 0 && drawn_ + 1 >= tree_.frame_) {
        if (change_ == Change::runs && states() == states_before_) {
            const double lasts = style(style::transition).value_or(0.0f);
            changed_at_ = tree_.now_ - std::max(lasts - (tree_.now_ - changed_at_), 0.0);
            states_before_ = old;
        } else if (change_ != Change::asked) {
            change_ = Change::asked;
            changed_in_ = tree_.frame_;
            states_before_ = old;
        }
    } else {
        change_ = Change::none;
    }
    Themes themes(*this);
    while (const Theme *t = themes.next()) {
        if ((t->layout_states() & changed) == state::none) continue;
        restyled();
        return;
    }
}

void Control::being_drawn() noexcept {
    if (drawn_ + 1 < tree_.frame_) change_ = Change::none;
    drawn_ = tree_.frame_;
}

StyleValue Control::value_now(StyleName name, StyleName part, StateMask states) const {
    const auto value = [&](StateMask in) {
        const StyleResult r = style(name, part, in);
        return r ? *r.value : StyleValue();
    };
    if (change_ == Change::none || states != this->states()) return value(states);
    const float lasts = style(style::transition).value_or(0.0f);
    if (change_ == Change::asked && changed_in_ != tree_.frame_) {
        change_ = Change::runs;
        changed_at_ = tree_.now_;
    }
    const double way = change_ == Change::runs && lasts > 0.0f ? (tree_.now_ - changed_at_) / lasts : 0.0;
    if (!(lasts > 0.0f) || (change_ == Change::runs && !(way < 1.0))) {
        change_ = Change::none;
        return value(states);
    }
    tree_.moving_ = true;
    const StyleValue from = value(states_before_), to = value(states);
    return equal(from, to) ? to : mixed(from, to, static_cast<float>(std::max(way, 0.0)));
}

std::optional<Color> Control::color_now(StyleName name, StyleName part, StateMask states) const {
    if (change_ == Change::none) {
        const Color *c = style(name, part, states).get<Color>();
        return c ? std::optional<Color>(*c) : std::nullopt;
    }
    const StyleValue v = value_now(name, part, states);
    const Color *c = std::get_if<Color>(&v);
    return c ? std::optional<Color>(*c) : std::nullopt;
}

bool Tree::set_default_theme(ThemeRef v) {
    if (v && v->styles() != styles_) return false;
    if (v == default_theme_) return true;
    default_theme_ = std::move(v);
    ++style_rev_;
    ++style_layout_;
    for (const Slot &s : slots_)
        if (s.control && !s.control->parent_) s.control->restyled();
    return true;
}

}  // namespace finlet
