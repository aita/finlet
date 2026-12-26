/*
 * A UI as JSON: `save_form` writes the widgets that a program made, `load_form` makes them again.
 * The files are those of the Python widgets' to_json and from_json too (docs/python.md):
 *
 *     {"format": "finlet.ui", "version": 1,
 *      "root": {"type": "VBox", "gap": 8, "children": [
 *          {"type": "Label", "text": "Name"},
 *          {"type": "Button", "name": "ok", "text": "OK", "classes": "primary"}]}}
 *
 *     finlet::Form form = finlet::load_form(ui, text);
 *     if (!form) return fail(form.error);           // "root.children[1].text: a text is wanted"
 *     form.get<finlet::Button>("ok")->on_press = [&] { ... };
 *     window.add_child(*form.root);
 *
 * What the widgets do stays in the program, by their names. A widget of the program's own can be in
 * a file when `register_widget` was told of it, and its `describe` names its fields.
 */
#ifndef FINLET_FORM_HPP
#define FINLET_FORM_HPP

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "finlet/widgets.hpp"

namespace finlet {

struct Json;

struct FormOptions {
    /* The program's picture of an ID, or null when it has none: an error. Without this function
       such a picture stays empty, and keeps its ID. */
    std::function<ImageRef(std::string_view id)> find_image;
    /* The bytes of a URI's file, by the program's or its engine's own loader. Without it a URI
       is a file's path, from `folder`. */
    std::function<bool(std::string_view uri, Vector<std::uint8_t> &bytes)> read_uri;
    std::string folder;
};

/* What `load_form` made. It keeps no widget: they live in the tree. */
class Form {
public:
    Widget *root = nullptr;    // null when something was wrong
    std::string error;         // ... which this says, with its place
    explicit operator bool() const noexcept { return root != nullptr; }

    /* The control of a name, or null when there is none (or it was destroyed). */
    Widget *find(std::string_view name) const noexcept;
    /* ... as a W; null also when it is another kind. */
    template <class W>
    W *get(std::string_view name) const noexcept {
        Widget *w = find(name);
        return w ? w->as<W>() : nullptr;
    }
    /* The radio buttons' group of a name, or null. */
    RadioGroupRef group(std::string_view name) const noexcept;

private:
    friend class Fields;
    friend Form load_form(Ui &, std::string_view, const FormOptions &);
    Ui *ui_ = nullptr;
    Vector<std::pair<std::string, ControlId>> names_;
    Vector<std::pair<std::string, RadioGroupRef>> groups_;
};

Form load_form(Ui &ui, std::string_view json, const FormOptions &options = {});

/* A widget and all inside it, as they are now. A picture is written as its `resource`, or its `uri`, or
   else as base64; with `embed`, always as base64. "", and why in `error`, when two have the
   same name. */
std::string save_form(Widget &root, bool embed = false, std::string *error = nullptr);

/* One field of a widget, by its name in a file: a flag, a number or a text (a choice's name, a colour as
   "#rrggbbaa"). For scripts and tools, which know a widget only by its names. */
using FieldValue = std::variant<std::monostate, bool, double, std::string>;
/* Its value now; std::monostate when the widget's `describe` names no such field, or it is of another
   kind. What every control has ("width", "grow") is asked of the control. */
FieldValue field(Widget &widget, std::string_view name);
/* False, and why in `error`, when there is no such field or it cannot have the value. */
bool set_field(Widget &widget, std::string_view name, const FieldValue &value, std::string *error = nullptr);

/* Makes a widget class known to `load_form`: it is made with a Ui alone, then its `describe`
   reads its fields. For the whole program, before the first form. */
void register_widget(std::string_view kind, Widget &(*make)(Ui &));
template <class W>
void register_widget() {
    register_widget(W::type, [](Ui &ui) -> Widget & { return make<W>(ui); });
}

/*
 * The fields of a widget in a file, for its `describe`. One function does both ways: reading, a
 * field that the file has is put into the variable (one that it does not have leaves it alone);
 * writing, the variable is written, and what is as in a new widget of the kind is left out.
 *
 *     void Lamp::describe(finlet::Fields &f) {
 *         f.color("light", light_);
 *         f.number("watts", watts_);
 *         if (f.reading()) set_on(true);
 *         f.children(*this);
 *     }
 *
 * What every control has (its name, size, place in a row, padding and so on) is read and written
 * without it, after it.
 */
class Fields {
public:
    bool reading() const noexcept { return reading_; }
    /* Only one field is wanted (`field`, `set_field`): the others are passed over, and what a widget
       does after a whole file is not to be done. */
    bool single() const noexcept;
    /* Reading: whether the file has the field. */
    bool has(std::string_view name) const noexcept;

    void number(std::string_view name, double &v);
    void number(std::string_view name, float &v);
    void whole(std::string_view name, int &v);
    void flag(std::string_view name, bool &v);
    void text(std::string_view name, std::string &v);
    /* "#rrggbb" or "#rrggbbaa". */
    void color(std::string_view name, Color &v);
    void numbers(std::string_view name, Vector<double> &v);
    void texts(std::string_view name, Vector<std::string> &v);
    /* One number for all four, or [left, top, right, bottom]. */
    void sides(std::string_view name, Edges &v);
    /* An enum by its names, in its order. */
    template <class E, std::size_t N>
    void choice(std::string_view name, E &v, const char *const (&names)[N]) {
        std::size_t i = static_cast<std::size_t>(v);
        index(name, i, names, N);
        v = static_cast<E>(i);
    }
    /* {"id": ...}, {"uri": ...} or {"base64": ...}. */
    void image(std::string_view name, ImageRef &v);
    void group(std::string_view name, RadioGroupRef &v);

    /* The widgets inside one, as a list of objects. */
    void children(Widget &of, std::string_view name = "children");
    /* The same for widgets that it keeps in its own way: reading, the new ones are added to the
       list; writing, the list is written. */
    void widgets(std::string_view name, Vector<Widget *> &list);
    /* Objects that are no widgets (a menu's items): `each` gets the fields of one. Writing, there
       are `count` of them; reading, as many as the file has. */
    void objects(std::string_view name, std::size_t count, const std::function<void(std::size_t, Fields &)> &each);
    /* A field that every control has is not written: the widget decides it itself. */
    void leave_out(std::string_view name) { left_out_.emplace_back(name); }

    /* Something is wrong with a field. (The first of a form is kept.) */
    void fail(std::string_view name, std::string_view what);
    bool failed() const noexcept;

private:
    struct Work;
    friend Form load_form(Ui &, std::string_view, const FormOptions &);
    friend std::string save_form(Widget &, bool, std::string *);
    friend FieldValue field(Widget &, std::string_view);
    friend bool set_field(Widget &, std::string_view, const FieldValue &, std::string *);

    Fields(Work &work, Json &data, std::string path, bool reading) noexcept
        : work_(work), data_(data), path_(std::move(path)), reading_(reading) {}
    bool skips(std::string_view name) const noexcept;
    const Json *read(std::string_view name, int kind, std::string_view what);
    void index(std::string_view name, std::size_t &i, const char *const *names, std::size_t count);
    void general(Widget &w);
    void finish();
    static Widget *load(Work &work, Json &data, const std::string &path);
    static Json save(Work &work, Widget &w, const std::string &path);

    Work &work_;
    Json &data_;
    std::string path_;
    bool reading_;
    Vector<std::string> known_{"type"}, left_out_;
};

}  // namespace finlet

#endif
