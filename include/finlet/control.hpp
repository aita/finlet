/*
 * The control tree and its layout.
 *
 * A Tree owns its Controls. A Control is a rectangle: its place in the tree,
 * what the program asked of its layout, and the rectangle the layout gave it.
 * What a widget adds (its content's size, its own arrangement of children) it
 * tells through a ControlDelegate; the core knows no widget.
 *
 * Names for controls: a Control * is valid until the control is destroyed. Code
 * that keeps a control for longer (a binding, a widget in another language)
 * keeps its ControlId, and asks Tree::get, which gives null once it is gone.
 *
 * The layout has two halves:
 * - measure, from the leaves up: a control's minimum size is its content's size
 *   plus its padding, raised to its min_size; a container's content is what its
 *   visible children need, each with its margin. A control whose height depends
 *   on its width (wrapped text, or a container holding some) is also measured at
 *   the width it gets: widths go down, heights come back up.
 * - arrange, from the root down: a container gives each visible child its place
 *   inside its own padding; a child of a control that is no container is placed
 *   by its anchor, or stays where it was put, as big as asked or as its minimum.
 *
 * Setters return false, and store nothing, for a value that makes no sense (not
 * finite, a negative length, anchors out of order); lengths and positions are at
 * most max_length. All of it runs on Finlet's one thread.
 */
#ifndef FINLET_CONTROL_HPP
#define FINLET_CONTROL_HPP

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "finlet/backend.hpp"
#include "finlet/memory.hpp"
#include "finlet/style.hpp"
#include "finlet/types.hpp"

namespace finlet {

class Control;
class Tree;
class Widget;   // widget.hpp

/* For max_size: no limit. */
inline constexpr float unlimited = std::numeric_limits<float>::infinity();

/* A control by number; one that was destroyed is not taken for a later one. */
struct ControlId {
    std::uint32_t index = 0;        // 0: no control
    std::uint32_t generation = 0;

    constexpr bool none() const noexcept { return index == 0; }
    friend constexpr bool operator==(ControlId, ControlId) noexcept = default;
};

/* How a control lays out its children. */
enum class LayoutKind : std::uint8_t {
    place,    // by their anchors, or where they were put; its content size is the delegate's
    panel,    // the same, and its content size is what its anchored children need
    flex,     // in a row or a column, by a subset of CSS flexbox
    grid,     // in cells, filled left to right and top to bottom
    center,   // at their minimum size, centred
    scroll,   // at the view's size or their own when bigger, moved by scroll_offset
    custom,   // by the delegate: content_size and arrange
};

enum class Direction : std::uint8_t { row, column };

/* Where a key moves the focus. */
enum class Arrow : std::uint8_t { left, right, up, down };

/* Where a control sits in the room it has across a line, or in a cell: over all
   of it, or at its own size at the start, the centre or the end. */
enum class Align : std::uint8_t { stretch, start, center, end };

/* A child's own Align; `automatic` takes its container's. */
enum class AlignSelf : std::uint8_t { automatic, stretch, start, center, end };

/* Where the room nobody grew into goes along a flex line. */
enum class Justify : std::uint8_t { start, center, end, space_between, space_around, space_evenly };

/* What a root with a design size does with a canvas of another shape. */
enum class ScaleMode : std::uint8_t {
    expand,   // grows along the longer axis, to fill the canvas
    fit,      // keeps the design size, centred, with empty bands
};

/* What a control's children fill, as fractions of its rectangle inside the
   padding, 0..1. Equal left and right (or top and bottom): a point, where the
   same fraction of the child sits. */
struct Anchor {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    static constexpr Anchor full() noexcept { return {0.0f, 0.0f, 1.0f, 1.0f}; }
    static constexpr Anchor point(float x, float y) noexcept { return {x, y, x, y}; }
    friend constexpr bool operator==(Anchor, Anchor) noexcept = default;
};

/* From one space to another: to = (x, y) + from * scale. */
struct Transform {
    float scale = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
};

struct ControlEvent;   // router.hpp
class Painter;         // paint.hpp

/*
 * What a widget tells the core about its control. One delegate may serve many
 * controls (Control::user tells them apart); it must outlive them.
 *
 * The measuring functions must not change any control. The tree refuses changes
 * to its structure while it measures; a property set then takes effect at the
 * next layout.
 */
class ControlDelegate {
public:
    virtual ~ControlDelegate() = default;

    /* The room the content needs, inside the padding (LayoutKind::place, custom).
       With a width: the height it needs at that width (its width is not read).
       Without: the narrowest width it can take, and its height with nothing
       wrapped. */
    virtual Vec2 content_size(Control &control, std::optional<float> width);
    /* Whether content_size's height depends on the width. */
    virtual bool height_depends_on_width(Control &control);
    /* LayoutKind::custom: gives the children their places, with Tree::place or
       Tree::place_rounded, in `content` (the control's rectangle inside its
       padding, in its own space). It may add, remove and change controls inside
       this one: this layout still sees them. */
    virtual void arrange(Control &control, Rect content);
    /* Whether a pointer at `p`, in the control's own space, is on it (a round
       button; a control whose part of the program is paused). By default: inside
       its rectangle. Must not change any control. */
    virtual bool has_point(Control &control, Vec2 p);
    /* An event for the control or for one inside it (see router.hpp). True: it is
       handled, and goes no further. */
    virtual bool event(Control &control, const ControlEvent &event);
    /* Draws the control, in its own space, before the controls inside it (paint.hpp). By
       default its box: background, border and focus ring. Must not change any control. */
    virtual void draw(Control &control, Painter &painter);
    /* Draws what is over the controls inside it, not clipped to it: the bars of a scroll. */
    virtual void draw_over(Control &control, Painter &painter);
    /* The control is being destroyed: the last call for it. It is out of the
       tree, but still has its children; none of them can be moved or kept. */
    virtual void destroyed(Control &control);
    /* The widget that it is, if it is one. */
    virtual Widget *widget() noexcept { return nullptr; }
};

/* A style value and what gives it. */
struct StyleSource {
    StyleName part, name;
    StyleResult result;                  // null value: the rule names a variable that is not there, or not of the kind
    const Control *from = nullptr;       // that control, or the one it is inherited from
    const Theme::Rule *rule = nullptr;   // null: it is that control's own
    StyleName variable;                  // the rule's, if it names one
};

class Control {
public:
    Control(const Control &) = delete;
    Control &operator=(const Control &) = delete;

    ControlId id() const noexcept { return id_; }
    Tree &tree() const noexcept { return tree_; }
    LayoutKind kind() const noexcept { return kind_; }
    ControlDelegate *delegate() const noexcept { return delegate_; }
    /* What the binding or widget keeps with the control; the core does not read it. */
    std::uint64_t user() const noexcept { return user_; }
    void set_user(std::uint64_t v) noexcept { user_ = v; }

    // ---- the tree (changed through Tree) ----
    Control *parent() const noexcept { return parent_; }
    /* In the order the layout takes them. With the same `z`, a later child is drawn
       over an earlier one. */
    std::span<Control *const> children() const noexcept { return children_; }
    /* Its children in the order they are drawn, back to front. Returns how many of
       them, those of a negative `z`, are drawn before the control itself. */
    std::size_t paint_order(Vector<Control *> &out) const;
    /* Its place among its siblings (or the roots of a window): a higher one is drawn
       over a lower one. Below 0, a child is behind its parent. */
    std::int32_t z() const noexcept { return z_; }
    void set_z(std::int32_t v) noexcept { z_ = v; }
    /* The top of the tree this control is in (itself without a parent). */
    Control &root() noexcept;
    /* Whether this is `ancestor` or a control inside it. */
    bool inside(const Control &ancestor) const noexcept;

    // ---- where it is ----
    /* The rectangle the layout gave it, padding included, in its parent's space
       (a root's: the canvas's, or its design space). */
    Rect rect() const noexcept { return as<Rect>(rect_); }
    /* The part inside the padding, in its own space (0, 0: its top-left corner). */
    Rect content_rect() const { return as<Rect>(content_box()); }
    /* The least the layout gives it: measured now, or kept from this layout. */
    Vec2 min_size();
    /* The height it needs at `width` (its padding included in both). */
    float height_for(float width);
    /* A root's space to the canvas; the identity without a design size. */
    Transform root_transform() const noexcept { return root_transform_; }

    /* Its own space to its window (a root's canvas), through the position and
       `scale` of every control it is in. */
    Transform transform() const noexcept;
    /* Its rectangle in the window, as drawn. */
    Rect window_rect() const noexcept;
    Vec2 to_window(Vec2 p) const noexcept;
    Vec2 from_window(Vec2 p) const noexcept;

    // ---- how it is drawn and hit (the layout does not see these) ----
    /* It and what is inside it are drawn this much bigger, about `pivot`. Above 0. */
    float scale() const noexcept { return scale_; }
    bool set_scale(float v);
    /* The point that `scale` keeps in place, as fractions of its size: (0.5, 0.5)
       by default, its middle. */
    Vec2 pivot() const noexcept { return as<Vec2>(pivot_); }
    bool set_pivot(Vec2 v);
    /* It and what is inside it are drawn this far from where the layout put it: for motion. */
    Vec2 shift() const noexcept { return as<Vec2>(shift_); }
    bool set_shift(Vec2 v);
    /* It and what is inside it are drawn this much see-through: 0 (not at all) to 1. */
    float opacity() const noexcept { return opacity_; }
    bool set_opacity(float v);
    /* Whether what is inside it shows only within its rectangle: true for a
       LayoutKind::scroll by default. */
    bool clips() const noexcept { return clips_; }
    void set_clips(bool v) noexcept { clips_ = v; }

    // ---- input ----
    /* Off: pointers go through it to what is behind (not through its children). */
    bool takes_pointer() const noexcept { return takes_pointer_; }
    void set_takes_pointer(bool v) noexcept { takes_pointer_ = v; }
    /* The pointer's shape over it (and over the controls inside it that ask for none). */
    std::optional<Cursor> cursor() const noexcept { return cursor_; }
    void set_cursor(std::optional<Cursor> v) noexcept { cursor_ = v; }
    /* A disabled control gets no events, and still hides what is behind it. */
    bool disabled() const noexcept { return disabled_; }
    void set_disabled(bool v);
    /* A root that, while it is visible, takes all the input of its window: a dialog. */
    bool modal() const noexcept { return modal_; }
    void set_modal(bool v) noexcept { modal_ = v; }
    /* Whether it can take the focus: by a press, Tab, the arrow keys or Router::focus. */
    bool focusable() const noexcept { return focusable_; }
    void set_focusable(bool v) noexcept { focusable_ = v; }
    /* The control that an arrow key goes to from this one, instead of the nearest that
       way. None by default. */
    ControlId neighbor(Arrow a) const noexcept { return neighbors_[static_cast<std::size_t>(a)]; }
    void set_neighbor(Arrow a, ControlId id) noexcept { neighbors_[static_cast<std::size_t>(a)] = id; }

    // ---- what was asked ----
    /* The position in the parent: of an anchored control, how far it is moved from
       its anchor point (on an axis where it stretches: nothing, see offset). A
       container ignores it. */
    Vec2 position() const noexcept { return as<Vec2>(position_); }
    bool set_position(Vec2 v);
    /* Moves the control now, without a layout: set_position for a control that is
       not anchored; an anchored one's position changes by as much as it moves. */
    bool move_to(Vec2 v);
    /* The size asked for, for a control that neither a container nor two anchors
       size; its minimum size wins. */
    Vec2 size() const noexcept { return as<Vec2>(size_); }
    bool set_size(Vec2 v);

    /* A control that is not visible takes no room (nor do the ones inside it). */
    bool visible() const noexcept { return visible_; }
    void set_visible(bool v);
    /* Whether it and every control it is in are visible. */
    bool shown() const noexcept;

    /* At least this big, padding included, whatever the content. */
    Vec2 min_size_asked() const noexcept { return as<Vec2>(min_); }
    bool set_min_size(Vec2 v);
    /* Growing and stretching stop here (`unlimited`: they do not); the minimum wins. */
    Vec2 max_size() const noexcept { return {max_.x, max_.y}; }
    bool set_max_size(Vec2 v);

    std::optional<Anchor> anchor() const noexcept { return anchor_; }
    bool set_anchor(std::optional<Anchor> v);
    /* How far each edge is inset from its anchor, on an axis that stretches. */
    Edges offset() const noexcept { return as_edges(offset_); }
    bool set_offset(Edges v);

    /* Room between the edges and the content, and around the control in a container:
       style values, as in effect. Setting one sets the control's own (see style). */
    Edges padding() const { return as_edges(box().padding); }
    bool set_padding(Edges v) { return set_style(style::padding, v); }
    Edges margin() const { return as_edges(box().margin); }
    bool set_margin(Edges v) { return set_style(style::margin, v); }

    // ---- in a flex or a grid ----
    /* The share of the free room it takes (0: none). */
    float grow() const noexcept { return grow_; }
    bool set_grow(float v);
    /* The share of the missing room it gives up, times its basis (flex). */
    float shrink() const noexcept { return shrink_; }
    bool set_shrink(float v);
    /* Its size along the line before growing or shrinking (none: its minimum size). */
    std::optional<float> basis() const noexcept { return basis_; }
    bool set_basis(std::optional<float> v);
    /* Across a flex line; up and down in a grid cell. */
    AlignSelf align_self() const noexcept { return align_self_; }
    void set_align_self(AlignSelf v);
    /* Along a grid cell. */
    AlignSelf justify_self() const noexcept { return justify_self_; }
    void set_justify_self(AlignSelf v);

    // ---- as a container ----
    /* Flex and grid: the room between children, and between lines (a style value). */
    float gap() const { return box().gap; }
    bool set_gap(float v) { return set_style(style::gap, v); }
    /* Flex. */
    Direction direction() const noexcept { return direction_; }
    void set_direction(Direction v);
    Justify justify() const noexcept { return justify_; }
    void set_justify(Justify v);
    Align align() const noexcept { return align_; }
    void set_align(Align v);
    bool wrap() const noexcept { return wrap_; }
    void set_wrap(bool v);
    /* Grid: at least 1. */
    std::uint32_t columns() const noexcept { return columns_; }
    bool set_columns(std::uint32_t v);

    // ---- LayoutKind::scroll ----
    /* The axes that scroll: down only by default. */
    bool scrolls_x() const noexcept { return scrolls_x_; }
    bool scrolls_y() const noexcept { return scrolls_y_; }
    void set_scroll_axes(bool x, bool y);
    /* The room a position bar takes beside contents that overflow: the style values
       bar_width and bar_gap together, unless one was set. */
    float gutter() const { return gutter_ ? *gutter_ : box().gutter; }
    bool set_gutter(float v);
    void clear_gutter();
    /* The size the contents are seen through, and theirs, at the last layout. */
    Vec2 view_size() const noexcept { return as<Vec2>(view_); }
    Vec2 contents_size() const noexcept { return as<Vec2>(contents_); }
    /* How far the contents are moved left and up: 0..max_scroll. */
    Vec2 scroll_offset() const noexcept { return as<Vec2>(scroll_); }
    Vec2 max_scroll() const noexcept { return as<Vec2>(scroll_limit()); }
    /* Moves the contents (clamped; a NaN leaves its axis alone), without a layout.
       Whether they moved. */
    bool scroll_to(Vec2 v);
    /* To the bottom, as it will be after the next layout. */
    void scroll_to_end();
    /* Scrolls so that a control inside is in view. Whether the contents moved. */
    bool reveal(const Control &inside);

    // ---- styles (see style.hpp) ----
    /* A style value of the control as it is now, or of a part in the control's states. */
    StyleResult style(StyleName name, StyleName part = {}) const { return style(name, part, states()); }
    /* ... in these states. (An inherited value is the parent's, in the parent's.) */
    StyleResult style(StyleName name, StyleName part, StateMask states) const;
    /* A value to draw it with: `style`'s, or, when its states just changed, one on the way there
       from what it was before (style::transition). std::monostate: it has none. */
    StyleValue value_now(StyleName name, StyleName part, StateMask states) const;
    std::optional<Color> color_now(StyleName name, StyleName part, StateMask states) const;
    std::optional<Color> color_now(StyleName name, StyleName part = {}) const { return color_now(name, part, states()); }
    /* (By `paint`: what changed while nobody saw it is not shown changing.) */
    void being_drawn() noexcept;
    /* The control's own value, which wins over every theme. False when it is not of the
       value's kind, or no such value was declared. */
    bool set_style(StyleName name, const StyleValue &value);
    /* Gives the value back to the themes. */
    void clear_style(StyleName name);
    /* Its own value, or null. */
    const StyleValue *own_style(StyleName name) const noexcept;
    std::span<const std::pair<StyleName, StyleValue>> own_styles() const noexcept { return own_; }
    /* Every value that something gives it as it is now, and what does: its own, the themes' and
       the inherited ones; its parts' after them. For an inspector: it is slow. */
    Vector<StyleSource> explain_style() const;

    /* A theme for this control and everything inside it, or null. False for one of other
       Styles than the tree's. */
    const ThemeRef &theme() const noexcept { return theme_; }
    bool set_theme(ThemeRef v);
    /* The type that rules select: a declared one, or none. */
    StyleName type() const noexcept { return type_; }
    bool set_type(StyleName v);
    /* The classes that rules select, each once, in the order given. As text: names with
       spaces between. */
    std::span<const StyleName> classes() const noexcept { return classes_; }
    bool set_classes(std::span<const StyleName> v);
    bool set_classes(std::string_view names);
    /* The states it is in. The widget sets those it declared; the others follow the
       Router and `disabled` (false for them). */
    StateMask states() const noexcept;
    bool set_state(StateMask which, bool on);
    /* For a root opened for a control (a menu, a tooltip): it takes the inherited values
       and the themes that this control has. False for a control inside it, or when it
       would end in a loop; a change of the tree that makes one drops it. */
    ControlId style_parent() const noexcept { return style_from_; }
    bool set_style_parent(ControlId v);

    // ---- as a root ----
    /* Lays the root out for this size and scales it to the canvas, whose size it
       otherwise takes from its anchor (none). Both lengths above 0. */
    std::optional<Vec2> design_size() const noexcept;
    bool set_design_size(std::optional<Vec2> v);
    ScaleMode scale_mode() const noexcept { return scale_mode_; }
    void set_scale_mode(ScaleMode v);

    /* The content's size may have changed (a new text): the next layout measures
       it again. The setters call this themselves. */
    void mark_layout() noexcept;

private:
    friend class Tree;
    friend class Router;   // (its states)
    friend struct LayoutPass;
    struct Themes;

    /* The style values the layout reads, as in effect. */
    struct Box {
        basic::Edges padding;
        basic::Edges margin;
        float gap = 0.0f;
        float gutter = 0.0f;
    };
    /* What the themes give for a value: good in any states that agree with `states` in
       the `relevant` ones. */
    struct Kept {
        StyleName name;
        StyleName part;
        StateMask relevant = state::none;
        StateMask states = state::none;
        bool inherits = false;   // no theme gives it: the parent's, or `result` at the top
        StyleResult result;
    };

    Control(Tree &tree, ControlId id, LayoutKind kind, ControlDelegate *delegate) noexcept
        : tree_(tree), id_(id), kind_(kind), delegate_(delegate), clips_(kind == LayoutKind::scroll) {}
    ~Control() = default;

    static constexpr Edges as_edges(basic::Edges e) noexcept { return edges(e.left, e.top, e.right, e.bottom); }
    basic::Rect content_box() const;
    const Box &box() const;
    const Kept &keep(StyleName name, StyleName part, StateMask states) const;
    const Control *style_up() const noexcept;
    bool end_style_loop() noexcept;
    void assign_states(StateMask which, StateMask to);
    void states_changed(StateMask old);
    void restyled() noexcept;
    void rematch() noexcept;
    void forget_measures() noexcept;
    basic::Vec2 scroll_limit() const noexcept;
    template <class T>
    void assign(T &field, T v) {
        if (field == v) return;
        field = v;
        mark_layout();
    }
    bool assign_length(float &field, float v);

    Tree &tree_;
    ControlId id_;
    LayoutKind kind_;
    ControlDelegate *delegate_;
    std::uint64_t user_ = 0;
    Control *parent_ = nullptr;
    Vector<Control *> children_;

    basic::Rect rect_;
    Transform root_transform_;

    basic::Vec2 position_;
    basic::Vec2 size_;
    basic::Vec2 min_;
    basic::Vec2 max_{unlimited, unlimited};
    std::optional<Anchor> anchor_;
    basic::Edges offset_;
    std::optional<float> basis_;
    float grow_ = 0.0f;
    float shrink_ = 1.0f;
    std::uint32_t columns_ = 2;
    AlignSelf align_self_ = AlignSelf::automatic;
    AlignSelf justify_self_ = AlignSelf::automatic;
    Direction direction_ = Direction::row;
    Justify justify_ = Justify::start;
    Align align_ = Align::stretch;
    ScaleMode scale_mode_ = ScaleMode::expand;
    ControlId neighbors_[4];
    std::int32_t z_ = 0;
    float scale_ = 1.0f;
    float opacity_ = 1.0f;
    basic::Vec2 pivot_{0.5f, 0.5f};
    basic::Vec2 shift_;
    bool clips_;
    bool takes_pointer_ = true;
    std::optional<Cursor> cursor_;
    bool disabled_ = false;
    bool modal_ = false;
    bool focusable_ = false;
    bool wrap_ = false;
    bool visible_ = true;
    bool scrolls_x_ = false;
    bool scrolls_y_ = true;
    bool dying_ = false;
    bool dirty_ = true;             // read on a root: its tree needs a layout
    std::optional<float> gutter_;
    basic::Vec2 view_;
    basic::Vec2 contents_;
    basic::Vec2 scroll_;
    bool to_end_ = false;
    basic::Vec2 design_;            // 0, 0: none
    basic::Vec2 canvas_{-1.0f, -1.0f};   // a root's, at its last layout

    StyleName type_;
    Vector<StyleName> classes_;
    Vector<std::pair<StyleName, StyleValue>> own_;
    ThemeRef theme_;
    ControlId style_from_;
    StateMask states_ = state::none;    // but for `disabled`
    /* Its change of states, while colours go from one to the other. */
    enum class Change : std::uint8_t { none, asked, runs };
    mutable Change change_ = Change::none;
    StateMask states_before_ = state::none;
    mutable double changed_at_ = 0.0;
    std::uint64_t changed_in_ = 0;      // the frame that was the last one then
    std::uint64_t drawn_ = 0;           // the last frame it was drawn in
    std::uint64_t styled_ = 0;          // a root's: Tree::style_layout_ at its last layout
    // Found styles, each with the Tree::style_rev_ it is of.
    mutable std::uint64_t kept_rev_ = 0;
    mutable std::uint64_t box_rev_ = 0;
    mutable StateMask box_states_ = state::none;
    mutable Vector<Kept> kept_;
    mutable Box box_;

    // Measurements kept during one pass (Tree::pass_), each with the pass it is of.
    std::uint64_t min_pass_ = 0;
    std::uint64_t depends_pass_ = 0;
    std::uint64_t heights_pass_ = 0;
    basic::Vec2 kept_min_;
    bool kept_depends_ = false;
    Vector<std::pair<float, float>> kept_heights_;   // width, height
};

class Tree {
public:
    /* Its styles' names: a table of its own, or one that several trees share. */
    explicit Tree(StylesRef styles = make_styles())
        : styles_(styles ? std::move(styles) : make_styles()) {}
    /* Destroys every control (with ControlDelegate::destroyed for each). */
    ~Tree();
    Tree(const Tree &) = delete;
    Tree &operator=(const Tree &) = delete;

    /* A new control, without a parent: a root until it is added to one. */
    Control &create(LayoutKind kind = LayoutKind::place, ControlDelegate *delegate = nullptr);
    /* The control, or null when it is gone (or `id` is none). */
    Control *get(ControlId id) const noexcept;
    std::size_t size() const noexcept { return count_; }
    /* One of its controls, or null when there is none: to destroy them all. */
    Control *any() const noexcept;

    const StylesRef &styles() const noexcept { return styles_; }
    /* The theme every lookup ends in, or null. False for one of other Styles. */
    /* The time of the frame to draw, for the colours that change with it; and whether, since then, one
       was drawn that is still on its way. */
    void begin_frame(double now) noexcept {
        now_ = now;
        ++frame_;
        moving_ = false;
    }
    bool moving() const noexcept { return moving_; }
    /* Off: colours change at once. */
    void set_motion(bool on) noexcept { motion_ = on; }

    const ThemeRef &default_theme() const noexcept { return default_theme_; }
    bool set_default_theme(ThemeRef v);

    /* The changes below return false, and do nothing, for controls of another tree
       or being destroyed, while a layout runs (except inside a control whose
       ControlDelegate::arrange is running), and while the tree is painted. */

    static constexpr std::size_t at_end = static_cast<std::size_t>(-1);
    /* Puts `child` in `parent` at `index` (counted without the child itself; past
       the end: last), taking it out of where it was. False also when `parent` is
       the child or inside it. */
    bool add_child(Control &parent, Control &child, std::size_t index = at_end);
    /* Takes a control out of its parent: it is a root again. */
    bool detach(Control &child);
    /* Destroys a control and the ones inside it. */
    bool destroy(Control &control);

    /* Lays out a root (a control without a parent) for a canvas of this size in
       logical pixels, if something in it changed or, for a root whose size follows
       the canvas, the canvas did. Whether it did. */
    bool layout(Control &root, Vec2 canvas);
    bool needs_layout(const Control &root, Vec2 canvas) const noexcept;

    /* Puts a control at a rectangle of its parent's space: for
       ControlDelegate::arrange. `place_rounded` puts its edges on whole pixels, so
       that neighbours neither overlap nor leave gaps. */
    bool place(Control &control, Rect r);
    bool place_rounded(Control &control, Rect r);

    /* The topmost control at `p`, a point of the root's canvas, among the root and
       the controls inside it; null when there is none. As of the last layout. */
    Control *hit_test(Control &root, Vec2 p);

private:
    friend class Control;
    friend struct LayoutPass;
    friend void paint(Control &root, Painter &painter);

    struct Slot {
        Control *control = nullptr;
        std::uint32_t generation = 0;
    };

    bool may_change(const Control &c) const noexcept;
    void unlink(Control &c) noexcept;
    void free(Control &c) noexcept;
    void destroy_now(Control &c);
    static Transform child_transform(const Transform &parent, const Control &c) noexcept;
    static Control *hit(Control &c, const Transform &parent, basic::Vec2 p);

    StylesRef styles_;
    ThemeRef default_theme_;
    std::uint64_t style_rev_ = 1;       // moves on when other rules may match
    bool style_links_ = false;          // a root was styled as a control of another
    std::uint64_t style_layout_ = 1;    // ... when a style value that a layout reads changes
    Vector<Slot> slots_{Slot{}};        // slot 0 is "none"
    Vector<std::uint32_t> free_slots_;
    std::size_t count_ = 0;
    std::uint64_t pass_ = 0;            // the last pass's number
    bool measuring_ = false;            // a pass runs (a layout, or a measurement alone)
    double now_ = 0.0;                  // begin_frame's
    std::uint64_t frame_ = 0;           // 0: nobody calls begin_frame, and colours change at once
    bool motion_ = true;
    mutable bool moving_ = false;
    bool painting_ = false;             // `paint` walks it
    Control *arranging_ = nullptr;      // whose ControlDelegate::arrange runs
};

}  // namespace finlet

#endif
