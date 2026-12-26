/*
 * Styles: how controls look, from rules that themes match by type, class, state and part.
 *
 * A style value is a named value a control is laid out or drawn with. Every control has
 * those of namespace `style`; a widget declares more of its own (a slider's
 * "track_height"). Control::style finds one, from the first of these that gives it:
 * 1. the control's own value (Control::set_style, set_padding, ...);
 * 2. the nearest theme (of the control, then of those it is in, then the tree's default)
 *    with a rule for that value that matches the control. An inner theme hides an outer
 *    one for each value it sets, whatever the states of the outer one's rule;
 * 3. for text_color, text_size and font, the control it is in, and at the top their
 *    initial values: white, 16 and the default font;
 * 4. for padding, margin and gap, nothing (0).
 * A part of a control has only the themes.
 *
 * A rule's selector is "[Type][.class]...[:state]...[::part]":
 * - Type is the control's type, or one it is based on (Styles::declare_type); "*" or
 *   none: any control;
 * - .class is one of its Control::classes;
 * - :state is one of its Control::states. The Router keeps hover, held, focus and
 *   focus_visible; a widget declares and sets its own ("checked");
 * - ::part is a part of a widget (a slider's "knob"). The widget says which states a part
 *   is in. States may also follow the part.
 * Inside one theme the rule with the most states wins, then with the most classes, then
 * with the closest type, then the later one. There are no descendant selectors: a theme
 * given to a control is for it and everything inside it.
 *
 * Names are numbers (StyleName) from a table, Styles, that a tree and its themes share.
 * All of it runs on Finlet's one thread.
 */
#ifndef FINLET_STYLE_HPP
#define FINLET_STYLE_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>

#include "finlet/memory.hpp"
#include "finlet/types.hpp"

namespace finlet {

/* A name in a Styles table: of a value, a type, a class, a part, a variable or a font. */
struct StyleName {
    std::uint32_t id = 0;   // 0: no name

    constexpr bool none() const noexcept { return id == 0; }
    friend constexpr bool operator==(StyleName, StyleName) noexcept = default;
};

/* The values and the part every table has. */
namespace style {
inline constexpr StyleName background{1};
inline constexpr StyleName border_color{2};
inline constexpr StyleName border_width{3};
inline constexpr StyleName radius{4};
inline constexpr StyleName padding{5};
inline constexpr StyleName margin{6};
inline constexpr StyleName gap{7};
inline constexpr StyleName text_color{8};
inline constexpr StyleName text_size{9};
inline constexpr StyleName font{10};
inline constexpr StyleName bar_width{11};    // of a scroll: its position bars
inline constexpr StyleName bar_gap{12};      // ... and the room beside them
inline constexpr StyleName focus_ring{13};   // a part
inline constexpr StyleName transition{14};   // seconds in which its colours go from one state to another
inline constexpr StyleName shadow{15};
}  // namespace style

/* A set of states, a bit each. */
using StateMask = std::uint64_t;

namespace state {
inline constexpr StateMask none = 0;
inline constexpr StateMask hover = 1;            // under a pointer
inline constexpr StateMask held = 2;             // it holds a pointer's button
inline constexpr StateMask focus = 4;
inline constexpr StateMask focus_visible = 8;    // it has the focus, and the last input was a key
inline constexpr StateMask disabled = 16;        // (then neither hover nor held)
inline constexpr StateMask base = 31;            // the ones above: not a widget's to set
}  // namespace state

/* An image stretched over a box but for its borders. `insets` are the borders' widths in
   pixels of the image, whose size is `size`; uv0 and uv1 say where in the texture it is. */
struct NineSlice {
    TextureId texture;
    Vec2 size = vec2(0.0f, 0.0f);
    Edges insets = edges(0.0f, 0.0f, 0.0f, 0.0f);
    Vec2 uv0 = vec2(0.0f, 0.0f);
    Vec2 uv1 = vec2(1.0f, 1.0f);
};

/* Colours one after the other along a line, from one point of a box to another: (0, 0) is its top-left corner,
   (1, 1) its bottom-right. */
struct Gradient {
    static constexpr std::size_t most = 4;
    Vec2 from = vec2(0.0f, 0.0f), to = vec2(0.0f, 1.0f);
    std::uint8_t count = 0;    // at least 2
    Color colors[most] = {};
    float at[most] = {};       // where on the line, 0 to 1, going up
};
/* `at` empty: evenly. More than Gradient::most are left out. */
Gradient gradient(std::span<const Color> colors, Vec2 from = vec2(0.0f, 0.0f), Vec2 to = vec2(0.0f, 1.0f),
                  std::span<const float> at = {}) noexcept;

/* What a box keeps from the light, under it. */
struct Shadow {
    Vec2 offset = vec2(0.0f, 2.0f);
    float blur = 8.0f;      // how wide its edges are
    float spread = 0.0f;    // how much bigger than the box it is
    Color color = rgba8(0, 0, 0, 96);
};

/* A font family by name (none: the default sans-serif), or a font of the program's. */
struct FontRef {
    StyleName family;
    std::uint64_t program = 0;   // not 0: the program's number for it

    friend constexpr bool operator==(FontRef, FontRef) noexcept = default;
};

/* (std::monostate: a background that draws nothing, or no shadow.) */
using StyleValue = std::variant<std::monostate, float, Vec2, Edges, Color, NineSlice, FontRef, Gradient, Shadow>;

bool equal(const StyleValue &a, const StyleValue &b) noexcept;

/* What a style value may be. Numbers are finite, and at most max_length. */
enum class StyleKind : std::uint8_t {
    number,
    length,       // a number, not negative
    sides,        // Edges, not negative; also given as one length for all, or a Vec2 (x: left and right)
    pair,         // a Vec2
    color,
    background,   // a Color, a Gradient, a NineSlice whose borders fit its image, or nothing
    font,
    shadow,       // a Shadow, or nothing
};

enum class StyleError : std::uint8_t {
    none,
    bad_selector,    // not [Type][.class]...[:state]...[::part]
    unknown_state,
    unknown_part,
    two_parts,
    unknown_value,   // no such style value was declared
    bad_value,       // not of the value's kind
    bad_name,        // of a variable
};

struct Selector {
    StyleName type;               // none: any
    Vector<StyleName> classes;    // each once, sorted
    StateMask states = state::none;
    StyleName part;

    friend bool operator==(const Selector &, const Selector &) = default;
};

/* The names of one or more trees and of their themes, and what was declared about them. */
class Styles {
public:
    Styles();
    Styles(const Styles &) = delete;
    Styles &operator=(const Styles &) = delete;

    /* The number of a name, made when it is new. "" is none. */
    StyleName name(std::string_view text);
    /* The number of a name, or none when nobody used it. */
    StyleName find(std::string_view text) const noexcept;
    /* Valid as long as the table. */
    std::string_view text(StyleName name) const noexcept;
    /* Whether it is a letter or _, then letters, digits, _ and -. */
    static bool is_identifier(std::string_view text) noexcept;

    /* The declarations return none (or no state) for a bad name, and for one declared
       already as something else; the same declaration again is fine. */

    /* A style value. `layout`: it changes how big a control is, or where things are in
       it (a colour or a background never does). */
    StyleName declare_value(std::string_view name, StyleKind kind, bool layout = true);
    StyleName declare_part(std::string_view name);
    /* At most 64 states, the five of every control included. */
    StateMask declare_state(std::string_view name);
    /* A type of control, based on another that was declared (or on none). Its name has
       no "-". Rules may name types that are not declared yet. */
    StyleName declare_type(std::string_view name, StyleName base = {});

    std::optional<StyleKind> value_kind(StyleName value) const noexcept;
    bool affects_layout(StyleName value) const noexcept;
    bool is_part(StyleName name) const noexcept;
    bool is_type(StyleName name) const noexcept;
    /* What a type is based on, or none. */
    StyleName base(StyleName type) const noexcept;
    StateMask state(StyleName name) const noexcept;
    /* The name of a state (one bit), or none. */
    StyleName state_name(StateMask one) const noexcept;

    StyleError parse(std::string_view text, Selector &out);
    /* The selector as text; parse gives it back. */
    Vector<char> selector_text(const Selector &selector) const;

    /* The value as its kind keeps it (sides are always Edges), or none when it is not
       of that kind. */
    static std::optional<StyleValue> checked(StyleKind kind, const StyleValue &value);
    /* What a control has when nothing gives the value, or null. */
    const StyleValue *initial(StyleName value) const noexcept;
    /* Whether a control takes it from the control it is in. */
    static bool inherited(StyleName value) noexcept;

private:
    struct Name {
        Vector<char> text;
        std::optional<StyleKind> value;
        bool layout = false;
        bool part = false;
        bool type = false;
        StyleName base;
        StateMask state = state::none;
    };

    const Name *get(StyleName name) const noexcept;
    Name *declarable(std::string_view text, StyleName &out);

    Vector<Name> names_;
    Vector<std::uint32_t> sorted_;     // by text
    Vector<StyleName> states_;         // by bit
    Vector<StyleValue> initials_;      // by StyleName::id; those of namespace `style`
};

using StylesRef = std::shared_ptr<Styles>;
StylesRef make_styles();

class ThemeBuilder;

/* Rules, and variables they may refer to. It does not change once it is made. */
class Theme {
public:
    struct Setting {
        StyleName name;
        StyleName variable;   // not none: the value is that variable's
        StyleValue value;
    };
    struct Rule {
        Selector selector;
        Vector<Setting> settings;
    };
    struct Variable {
        StyleName name;
        StyleValue value;
    };

    const StylesRef &styles() const noexcept { return styles_; }
    /* In order; each selector once. */
    std::span<const Rule> rules() const noexcept { return rules_; }
    std::span<const Variable> variables() const noexcept { return variables_; }

    /* The best rule's setting of `name` for a control of this type (or its part) in these
       states, or null. Adds to `relevant` the states the answer depends on. */
    const Setting *match(StyleName type, std::span<const StyleName> classes, StateMask states, StyleName part,
                         StyleName name, StateMask &relevant) const noexcept;
    /* The states with a rule that changes a layout. */
    StateMask layout_states() const noexcept { return layout_states_; }
    const Variable *variable(StyleName name) const noexcept;
    /* A variable of this theme as a value of the kind, or null when it is not one. */
    const StyleValue *value_of(const Variable &variable, StyleKind kind) const noexcept;

    /* (For ThemeBuilder::build.) */
    class Key {
        friend class ThemeBuilder;
        Key() {}
    };
    Theme(Key, StylesRef styles, Vector<Rule> rules, Vector<Variable> variables);

private:
    /* The settings by part and name, the ones that win first. */
    struct Entry {
        StyleName part;
        StyleName name;
        int states = 0;
        std::size_t classes = 0;
        std::uint32_t rule = 0;
        std::uint32_t setting = 0;
    };

    StylesRef styles_;
    Vector<Rule> rules_;
    Vector<Variable> variables_;
    Vector<std::optional<StyleValue>> sides_;   // each variable's, when it can be sides
    Vector<Entry> index_;
    StateMask layout_states_ = state::none;
};

using ThemeRef = std::shared_ptr<const Theme>;

/* Makes a theme. A call that returns an error changes nothing. */
class ThemeBuilder {
public:
    explicit ThemeBuilder(StylesRef styles) : styles_(std::move(styles)) {}

    /* Takes the rules and variables of another theme, over the ones here. False for a
       theme of other Styles. */
    bool extend(const Theme &base);
    /* A selector set before keeps its place among the rules, and its other values. */
    StyleError set(std::string_view selector, std::string_view name, const StyleValue &value);
    /* The value is a variable's: looked up in this theme, then in those outside it. */
    StyleError set_variable(std::string_view selector, std::string_view name, std::string_view variable);
    /* Any value: whether it is of the right kind is known where a rule uses it. */
    StyleError variable(std::string_view name, const StyleValue &value);

    /* The theme; the builder keeps what it has, to go on from. */
    ThemeRef build() const;

private:
    StyleError add(std::string_view selector, std::string_view name, StyleName variable, const StyleValue *value);
    void put(const Selector &selector, const Theme::Setting &setting);
    void put(const Theme::Variable &variable);

    StylesRef styles_;
    Vector<Theme::Rule> rules_;
    Vector<Theme::Variable> variables_;
};

enum class StyleStatus : std::uint8_t {
    found,
    missing,         // nothing gives it
    no_variable,     // the rule that wins names a variable that no theme has
    bad_variable,    // ... or one that is not of the value's kind
};

/* A value that was looked up. The pointer is good until a style in the tree changes. */
struct StyleResult {
    StyleStatus status = StyleStatus::missing;
    const StyleValue *value = nullptr;   // null unless found
    StyleName variable;                  // the one that failed

    explicit operator bool() const noexcept { return value != nullptr; }
    /* The value as a T (float, Vec2, Edges, Color, ...), or null. */
    template <class T>
    const T *get() const noexcept { return std::get_if<T>(value); }
    template <class T>
    T value_or(T fallback) const noexcept {
        const T *v = get<T>();
        return v ? *v : fallback;
    }
};

}  // namespace finlet

#endif
