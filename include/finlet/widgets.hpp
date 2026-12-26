/*
 * Finlet's basic widgets: text, buttons, choices, sliders and pictures. See widget.hpp for how a
 * widget is made and how long it lives.
 *
 * What a program reads and sets often are plain fields; what changes the look or the size at
 * once has a setter. A widget calls the program's functions (`on_press`, `on_change`) for what the
 * user does, not for what the program sets.
 */
#ifndef FINLET_WIDGETS_HPP
#define FINLET_WIDGETS_HPP

#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "finlet/bitmap.hpp"
#include "finlet/widget.hpp"

namespace finlet {

// ---- text ----

/* Text. It does not take the pointer. */
class Label : public Is<Label, Widget> {
public:
    static constexpr const char *type = "Label";
    explicit Label(Ui &ui, std::string_view text = {});

    const std::string &text() const noexcept { return text_; }
    void set_text(std::string_view text);
    bool wrap() const noexcept { return wrap_; }
    void set_wrap(bool on);
    TextOverflow overflow() const noexcept { return overflow_; }
    void set_overflow(TextOverflow v);
    TextAlign align = TextAlign::start, valign = TextAlign::center;

    Vec2 measure(std::optional<float> width) override;
    bool wraps() const override { return wrap_; }
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    std::string text_;
    bool wrap_ = false;
    TextOverflow overflow_ = TextOverflow::visible;
};

/* A line of a list, with a dot before it. */
class Bullet : public Is<Bullet, Label> {
public:
    static constexpr const char *type = "Bullet";
    explicit Bullet(Ui &ui, std::string_view text = {});
    void paint(Painter &p) override;
};

// ---- buttons ----

/* Calls `on_press` when it is clicked, or confirmed with the keys. Its class "primary" makes it
   the one that stands out. */
class Button : public Is<Button, Widget> {
public:
    static constexpr const char *type = "Button";
    explicit Button(Ui &ui, std::string_view text = {}, std::function<void()> on_press = {});

    std::function<void()> on_press;
    const std::string &text() const noexcept { return text_; }
    void set_text(std::string_view text);
    /* Drawn as pushed in: the tool in use. */
    bool checked() const noexcept { return checked_; }
    void set_checked(bool on);
    /* As the user does it. */
    virtual void press() { call(on_press); }

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    std::string text_;
    bool checked_ = false;
};

/* Text to click: it calls `on_press`, or opens its `url`. */
class Link : public Is<Link, Button> {
public:
    static constexpr const char *type = "Link";
    explicit Link(Ui &ui, std::string_view text = {}, std::string_view url = {});
    std::string url;
    void press() override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;
};

/* A line of text that is chosen or not (`checked`); a click changes it. */
class Selectable : public Is<Selectable, Button> {
public:
    static constexpr const char *type = "Selectable";
    explicit Selectable(Ui &ui, std::string_view text = {}, bool checked = false);
    std::function<void(bool)> on_change;
    void press() override;
    void paint(Painter &p) override;
};

enum class Side : std::uint8_t { left, right, up, down };

/* A small button with an arrow. */
class ArrowButton : public Is<ArrowButton, Button> {
public:
    static constexpr const char *type = "ArrowButton";
    explicit ArrowButton(Ui &ui, Side direction = Side::right, std::function<void()> on_press = {});
    Side direction;
    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;
};

// ---- on or off ----

/* A widget whose value the user changes: `on_edit_begin`, its `on_change` for each change, and
   `on_edit_end`. A slider's edit lasts from the press to the release. One undo step is one edit. */
class Edited : public Is<Edited, Widget> {
public:
    static constexpr const char *type = "Edited";
    std::function<void()> on_edit_begin, on_edit_end;
    bool editing() const noexcept { return editing_; }
    void begin_edit();
    void end_edit();

protected:
    Edited(Ui &ui, std::string_view style_type, LayoutKind layout = LayoutKind::place);

private:
    bool editing_ = false;
};

/* On or off, with a mark. */
class Checkbox : public Is<Checkbox, Edited> {
public:
    static constexpr const char *type = "Checkbox";
    explicit Checkbox(Ui &ui, std::string_view text = {}, bool checked = false);

    std::function<void(bool)> on_change;
    const std::string &text() const noexcept { return text_; }
    void set_text(std::string_view text);
    bool checked() const noexcept { return checked_; }
    void set_checked(bool on);
    /* Neither on nor off: what it stands for differs. A click turns it on. */
    bool mixed() const noexcept { return mixed_; }
    void set_mixed(bool on);
    /* As the user does it. */
    void toggle();

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    std::string text_;
    bool checked_ = false, mixed_ = false;
};

/* On or off, as a switch. */
class Toggle : public Is<Toggle, Checkbox> {
public:
    static constexpr const char *type = "Toggle";
    explicit Toggle(Ui &ui, std::string_view text = {}, bool on = false);
    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    double place_ = 0.0, last_ = -1.0;    // of the knob, and when it moved
    bool painted_ = false;
};

class RadioButton;

/* The choice that RadioButtons share: one of them is on. */
class RadioGroup {
public:
    explicit RadioGroup(std::string_view value = {}) : value_(value) {}
    std::function<void(const std::string &)> on_change;
    const std::string &value() const noexcept { return value_; }
    void set_value(std::string_view value);
    /* As the user does it. */
    void choose(std::string_view value);

private:
    friend class RadioButton;
    std::string value_;
    Vector<RadioButton *> buttons_;
};
using RadioGroupRef = std::shared_ptr<RadioGroup>;

/* One of the choices of a RadioGroup. `value` is its text unless it is given. */
class RadioButton : public Is<RadioButton, Widget> {
public:
    static constexpr const char *type = "RadioButton";
    /* Without a group: alone in one of its own. */
    explicit RadioButton(Ui &ui, std::string_view text = {}, RadioGroupRef group = nullptr, std::string_view value = {});

    const std::string &text() const noexcept { return text_; }
    void set_text(std::string_view text);
    const std::string &value() const noexcept { return value_.empty() ? text_ : value_; }
    const RadioGroupRef &group() const noexcept { return group_; }
    void set_group(RadioGroupRef group);
    bool checked() const noexcept { return group_->value() == value(); }

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void gone() override;
    void describe(Fields &f) override;

private:
    std::string text_, value_;
    RadioGroupRef group_;
};

// ---- numbers along a line ----

/* A number between `min` and `max`, in steps when `step` is not 0. `vertical`: upwards.
   `logarithmic`: each part of the way multiplies it by as much; `min` is then above 0. */
class Slider : public Is<Slider, Edited> {
public:
    static constexpr const char *type = "Slider";
    explicit Slider(Ui &ui, double value = 0.0, double min = 0.0, double max = 1.0, double step = 0.0);

    std::function<void(double)> on_change;
    double value, min, max, step;
    bool vertical = false, logarithmic = false;    // (set before it is laid out)

    /* How far along the value is: 0 to 1. And the value that far along. */
    double fraction() const;
    double value_at(double fraction) const;
    /* As the user does it. */
    void choose(double value);

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;
};

/* Two numbers between `min` and `max`, the ends of a range. The pointer moves the nearer one, and
   the keys the one that was moved last. */
class RangeSlider : public Is<RangeSlider, Edited> {
public:
    static constexpr const char *type = "RangeSlider";
    explicit RangeSlider(Ui &ui, double low = 0.0, double high = 1.0, double min = 0.0, double max = 1.0, double step = 0.0);

    std::function<void(double, double)> on_change;
    double low, high, min, max, step;
    /* Moves the end that is in hand, up to the other one, as the user does it. */
    void choose(double value);

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    double fraction(double value) const;
    bool upper_ = true;    // which end moves
};

// ---- to look at ----

/* How far something is: 0 to 1, with a text over it if there is one. `busy`: nobody knows how far,
   and a piece runs along it. */
class ProgressBar : public Is<ProgressBar, Widget> {
public:
    static constexpr const char *type = "ProgressBar";
    explicit ProgressBar(Ui &ui, double value = 0.0, std::string_view text = {});
    double value;
    bool busy = false;
    const std::string &text() const noexcept { return text_; }
    void set_text(std::string_view text);

    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    std::string text_;
};

/* Turns while the program is busy. */
class Spinner : public Is<Spinner, Widget> {
public:
    static constexpr const char *type = "Spinner";
    explicit Spinner(Ui &ui);
    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
};

/* A thin line across a column, maybe with a heading in it; `vertical`: across a row. */
class Separator : public Is<Separator, Widget> {
public:
    static constexpr const char *type = "Separator";
    explicit Separator(Ui &ui, std::string_view text = {}, bool vertical = false);
    std::string text;    // (set before it is laid out)
    bool vertical;
    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;
};

/* A widget that a function draws, in a rectangle from (0, 0). */
class Drawing : public Is<Drawing, Widget> {
public:
    static constexpr const char *type = "Drawing";
    explicit Drawing(Ui &ui, Vec2 size = vec2(0.0f, 0.0f), std::function<void(Painter &, Rect)> draw = {});
    std::function<void(Painter &, Rect)> on_draw;
    void paint(Painter &p) override;
};

// ---- pictures ----

/* A picture that widgets show: a bitmap of Finlet's, or a texture that the program made. */
class Image {
public:
    /* Shows the bitmap, which it keeps; its texture goes with the Image. */
    Image(Ui &ui, std::shared_ptr<Bitmap> bitmap, bool smooth = true);
    /* A texture of the program's own, `size` pixels large. */
    Image(TextureId texture, Vec2 size);
    /* Empty: it has only a name, for a picture that the program does not have yet. */
    Image() = default;
    ~Image();
    Image(const Image &) = delete;
    Image &operator=(const Image &) = delete;

    TextureId texture() const noexcept { return texture_; }
    Vec2 size() const noexcept;
    const std::shared_ptr<Bitmap> &bitmap() const noexcept { return bitmap_; }
    bool smooth() const noexcept { return smooth_; }

    /* What stands for it in a file (form.hpp): the program's own name for it, or where it is from. */
    std::string resource, uri;

private:
    std::weak_ptr<Textures> textures_;
    TextureId texture_;
    std::shared_ptr<Bitmap> bitmap_;
    basic::Vec2 size_;
    bool smooth_ = true;
};
using ImageRef = std::shared_ptr<Image>;

/* From a picture file's bytes; null when they are none. */
ImageRef decode_image(Ui &ui, std::span<const std::uint8_t> file, bool smooth = true);

enum class Fit : std::uint8_t {
    contain,    // all of it
    cover,      // no gaps
    stretch,
    none,
};

class Picture : public Is<Picture, Widget> {
public:
    static constexpr const char *type = "Picture";
    explicit Picture(Ui &ui, ImageRef image = nullptr, Fit fit = Fit::contain);
    const ImageRef &image() const noexcept { return image_; }
    void set_image(ImageRef image);
    Fit fit;
    Color tint = rgba8(255, 255, 255, 255);

    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    ImageRef image_;
};

/* A button with a picture, and a text beside it if there is one. */
class PictureButton : public Is<PictureButton, Button> {
public:
    static constexpr const char *type = "PictureButton";
    explicit PictureButton(Ui &ui, ImageRef image = nullptr, std::string_view text = {}, float size = 0.0f);
    const ImageRef &image() const noexcept { return image_; }
    void set_image(ImageRef image);
    /* How high the picture is; 0: its own size. */
    float size() const noexcept { return size_; }
    void set_size(float v);

    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    basic::Vec2 picture() const;
    ImageRef image_;
    float size_;
};

// ---- for widgets of a program's own ----

/* A filled triangle around a point. */
void draw_arrow(Painter &p, Side direction, Vec2 centre, float radius, Color color);
/* What closes something. */
void draw_cross(Painter &p, Vec2 centre, float radius, Color color);
/* The nearest value that is a step from `min`, and between `min` and `max`. */
double snapped(double value, double min, double max, double step) noexcept;

}  // namespace finlet

#endif
