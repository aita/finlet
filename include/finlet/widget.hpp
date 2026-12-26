/*
 * Widget: the base of Finlet's widgets (widgets.hpp) and of a program's own, and the boxes that
 * widgets are laid out in.
 *
 *     auto &column = finlet::make<finlet::VBox>(ui);
 *     column.add<finlet::Label>("Name");
 *     auto &ok = column.add<finlet::Button>("OK");
 *     ok.on_press = [&] { ... };
 *     ok->set_grow(1);                 // -> is its Control: size, anchor, styles
 *     column.show();                   // in window 0
 *
 * A widget is its control's delegate, and lives as long as the control: destroying the control
 * (or one that it is in) ends the widget. What runs then may finish: its memory goes with
 * the next frame. Widgets are made only with `make` and `add`, for a Ui that outlives them.
 *
 * A widget of the program's own derives from Is<Own, Widget>, which needs its name:
 *
 *     class Lamp : public finlet::Is<Lamp, finlet::Widget> {
 *     public:
 *         static constexpr const char *type = "Lamp";
 *         explicit Lamp(finlet::Ui &ui) : Is(ui, finlet::LayoutKind::place, "Lamp") {}
 *         finlet::Vec2 measure(std::optional<float>) override { return finlet::vec2(20, 20); }
 *         void paint(finlet::Painter &p) override { ... }
 *     };
 */
#ifndef FINLET_WIDGET_HPP
#define FINLET_WIDGET_HPP

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "finlet/memory.hpp"
#include "finlet/paint.hpp"
#include "finlet/router.hpp"
#include "finlet/scroll.hpp"
#include "finlet/ui.hpp"

namespace finlet {

class Fields;   // form.hpp

namespace detail {
/* What shows tooltips and closes popups with their window (popups.cpp). */
void use_popups(Ui &ui);
}  // namespace detail

/* Its address stands for the class. (Not const: equal constants may share one.) */
template <class W>
inline char widget_class = 0;

class Widget : public ScrollDelegate {
public:
    static constexpr const char *type = "Control";
    /* An empty box, drawn as its styles say. */
    explicit Widget(Ui &ui) : Widget(ui, LayoutKind::place) {}
    Widget(const Widget &) = delete;
    Widget &operator=(const Widget &) = delete;

    // ---- its control ----
    Ui &ui() const noexcept { return ui_; }
    /* Until it is destroyed. */
    bool alive() const noexcept { return control_ != nullptr; }
    Control &control() const noexcept { return *control_; }
    Control *operator->() const noexcept { return control_; }
    ControlId id() const noexcept { return id_; }
    /* The widget of a control, or null. */
    static Widget *of(Control *control) noexcept {
        return control && control->delegate() ? control->delegate()->widget() : nullptr;
    }
    Widget *parent() const noexcept { return control_ ? of(control_->parent()) : nullptr; }
    /* The widgets among its control's children, in order. */
    Vector<Widget *> children() const;

    /* A new widget inside it, last. */
    template <class W, class... Args>
    W &add(Args &&...args);
    /* Puts a widget inside it, last or before the one at `index`. False as Tree::add_child. */
    bool add_child(Widget &child, std::size_t index = Tree::at_end);
    /* Makes it a root of a window, over what is there. */
    bool show(WindowId window = 0);
    /* Ends it and the ones inside it. False while the tree is laid out or drawn. */
    bool destroy();
    /* Ends the ones inside it. */
    void clear();

    /* The name of its class, and whether it is of a class or of one made from it. */
    virtual const char *kind() const noexcept { return type; }
    virtual bool is(const void *widget_class_address) const noexcept {
        return widget_class_address == &widget_class<Widget>;
    }
    /* It as a W, or null. */
    template <class W>
    W *as() noexcept { return is(&widget_class<W>) ? static_cast<W *>(this) : nullptr; }

    // ---- what a program gives it ----
    std::string name;        // the program's own, by which Form finds it (form.hpp)
    std::string tooltip;
    /* Files that the user drops on it or on what is inside, from outside the program: the paths.
       While they are over it, it has the state "files". */
    std::function<void(const Vector<std::string> &)> on_files;

    // ---- its styles, by name ----
    float number(std::string_view value, float fallback = 0.0f, std::string_view part = {}) const;
    Color color(std::string_view value, Color fallback = rgba8(0, 0, 0, 0), std::string_view part = {}) const;
    /* The font, size and colour of its text. */
    TextBox look(std::string_view part = {}) const;
    /* What a line of a widget takes, the same for them all. */
    static float line_height(const TextBox &look) noexcept;
    /* States of its own ("checked"); declared when they are new. */
    void set_state(std::string_view state, bool on);

    // ---- for a widget to override ----
    /* The room its content needs, as ControlDelegate::content_size. */
    virtual Vec2 measure(std::optional<float> width);
    /* Whether the height that `measure` gives depends on the width. */
    virtual bool wraps() const { return false; }
    /* LayoutKind::custom: places the ones inside it, with Tree::place. */
    virtual void place(Rect content);
    virtual bool hit(Vec2 point);
    /* An event for it or for one inside it; true: it is dealt with. And before the one inside it
       sees it. */
    virtual bool on_event(const ControlEvent &) { return false; }
    virtual bool on_capture(const ControlEvent &) { return false; }
    /* Draws it, before the ones inside it: by default its style's box. And over them. */
    virtual void paint(Painter &painter);
    virtual void paint_over(Painter &) {}
    /* It was destroyed: its control is gone, and maybe the Ui is about to go. */
    virtual void gone() {}
    /* Its fields in a file: reads or writes each (form.hpp). */
    virtual void describe(Fields &fields);

    // ---- the delegate ----
    Widget *widget() noexcept final { return this; }
    Vec2 content_size(Control &, std::optional<float> width) final { return measure(width); }
    bool height_depends_on_width(Control &) final { return wraps(); }
    void arrange(Control &, Rect content) final { place(content); }
    bool has_point(Control &, Vec2 p) final { return hit(p); }
    bool event(Control &, const ControlEvent &event) final;
    void draw(Control &, Painter &painter) final { paint(painter); }
    void draw_over(Control &, Painter &painter) final;
    void destroyed(Control &) final;

    static void *operator new(std::size_t bytes) { return allocate(bytes, alignof(std::max_align_t)); }
    static void operator delete(void *p, std::size_t bytes) { release(p, bytes, alignof(std::max_align_t)); }
    ~Widget() override = default;    // (the Ui's to call)

protected:
    /* `style_type`: what a theme's rules know it by; declared when it is new. "": nothing. */
    Widget(Ui &ui, LayoutKind layout, std::string_view style_type = {});
    void set_type(std::string_view style_type);

    /* The size of its control, as of the last layout. */
    float width() const noexcept { return control_ ? static_cast<float>(control_->rect().w) : 0.0f; }
    float height() const noexcept { return control_ ? static_cast<float>(control_->rect().h) : 0.0f; }
    Rect bounds() const noexcept { return rect(0.0f, 0.0f, width(), height()); }
    /* The part inside its padding. */
    basic::Rect inner() const { return control_ ? finlet::as<basic::Rect>(control_->content_rect()) : basic::Rect{}; }
    /* Its content's size changed. */
    void mark() noexcept {
        if (control_) control_->mark_layout();
    }
    /* Calls one of the program's functions, if there is one. */
    template <class... Args, class... Given>
    static void call(const std::function<void(Args...)> &f, Given &&...given) {
        if (f) f(std::forward<Given>(given)...);
    }
    StyleName style_name(std::string_view text) const noexcept { return ui_.styles().find(text); }

private:
    Ui &ui_;
    Control *control_;
    ControlId id_;
};

/* What a widget class derives from, over the class it extends: `as` then knows it. */
template <class Own, class Base>
class Is : public Base {
public:
    const char *kind() const noexcept override { return Own::type; }
    bool is(const void *c) const noexcept override { return c == &widget_class<Own> || Base::is(c); }

protected:
    template <class... Args>
    explicit Is(Args &&...args) : Base(std::forward<Args>(args)...) {}
};

/* A new widget, in no other and not shown yet. */
template <class W, class... Args>
W &make(Ui &ui, Args &&...args) {
    return *new W(ui, std::forward<Args>(args)...);
}
template <class W, class... Args>
W &Widget::add(Args &&...args) {
    W &w = make<W>(ui_, std::forward<Args>(args)...);
    add_child(w);
    return w;
}

// ---- boxes ----

/* A box for other widgets. They sit by their anchors, and it is as big as those need: one
   without an anchor stays where it is put, and does not count. */
class Panel : public Is<Panel, Widget> {
public:
    static constexpr const char *type = "Panel";
    explicit Panel(Ui &ui) : Is(ui, LayoutKind::panel, "Panel") {}
};

/* What a window shows, over all of it, without a look of its own. */
class Root : public Is<Root, Widget> {
public:
    static constexpr const char *type = "Root";
    explicit Root(Ui &ui);
};

struct FlexOptions {
    std::optional<float> gap;    // none: the theme's
    Align align = Align::stretch;
    Justify justify = Justify::start;
    bool wrap = false;
};
/* A row or a column. Children with `grow` share the free room. */
class Flex : public Is<Flex, Widget> {
public:
    static constexpr const char *type = "Flex";
    explicit Flex(Ui &ui, Direction direction = Direction::row, const FlexOptions &options = {});
    void describe(Fields &fields) override;
};
class HBox : public Is<HBox, Flex> {
public:
    static constexpr const char *type = "HBox";
    explicit HBox(Ui &ui, const FlexOptions &options = {}) : Is(ui, Direction::row, options) {}
};
class VBox : public Is<VBox, Flex> {
public:
    static constexpr const char *type = "VBox";
    explicit VBox(Ui &ui, const FlexOptions &options = {}) : Is(ui, Direction::column, options) {}
};

/* Cells, filled left to right and top to bottom. */
class Grid : public Is<Grid, Widget> {
public:
    static constexpr const char *type = "Grid";
    explicit Grid(Ui &ui, std::uint32_t columns = 2, std::optional<float> gap = {});
    void describe(Fields &fields) override;
};

/* What is in it, in its middle, at its own size. */
class Center : public Is<Center, Widget> {
public:
    static constexpr const char *type = "Center";
    explicit Center(Ui &ui);
};

/* Empty room that grows, in a Flex. */
class Spacer : public Is<Spacer, Widget> {
public:
    static constexpr const char *type = "Spacer";
    explicit Spacer(Ui &ui, float grow = 1.0f);
};

/* A view of a widget that may be bigger. The wheel, its bars, a drag and the keys move it. */
class Scroll : public Is<Scroll, Widget> {
public:
    static constexpr const char *type = "Scroll";
    explicit Scroll(Ui &ui, bool horizontal = false, bool vertical = true);
    void describe(Fields &fields) override;
};

}  // namespace finlet

#endif
