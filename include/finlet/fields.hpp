/*
 * What the user types: TextInput, on one line or several, and fields for numbers: NumberField,
 * SpinBox, DragNumber, AngleField, and VectorField for several. See widgets.hpp.
 *
 * Text is UTF-8, and a position in it a byte offset, as in text.hpp. `max_length` counts
 * characters.
 */
#ifndef FINLET_FIELDS_HPP
#define FINLET_FIELDS_HPP

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include "finlet/backend.hpp"
#include "finlet/widgets.hpp"

namespace finlet {

/* A line of text to type, or several (`multiline`: Enter makes a new one, and Ctrl+Enter
   submits). A widget that derives from it hears of each change in `changed`. */
class TextInput : public Is<TextInput, Edited> {
public:
    static constexpr const char *type = "TextInput";
    explicit TextInput(Ui &ui, std::string_view text = {});

    /* (A change of these that changes the size is followed by a layout only when something else
       asks for one: set them before it is laid out.) */
    std::string placeholder;
    bool password = false, multiline = false;
    int max_length = 0;       // 0: any
    TextInputKind input_kind = TextInputKind::text;    // what a keyboard on a screen is for
    int rows = 4;             // of several lines: how high it wants to be
    float columns = 12.0f;    // ... and wide, in text sizes
    std::function<void(const std::string &)> on_change, on_submit;

    const std::string &text() const noexcept { return text_; }
    /* The program's: it forgets the undo steps. */
    void set_text(std::string_view text);
    std::size_t caret() const noexcept { return caret_; }
    /* Its first byte and the one after it. */
    std::pair<std::size_t, std::size_t> selection() const noexcept;
    std::string selected_text() const;
    /* What an input method is composing. */
    const std::string &composition() const noexcept { return composing_; }
    void select(std::size_t begin, std::size_t end);
    void select_all() { select(0, text_.size()); }

    /* As the user types it: in place of the selection. */
    void insert(std::string_view text) { insert(text, Run::none); }
    bool undo() { return step(undo_, redo_); }
    bool redo() { return step(redo_, undo_); }
    virtual void submit();
    void copy();
    void cut();

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

protected:
    /* What of typed or pasted text comes in. */
    virtual std::string allowed(std::string_view text) const;
    /* The user changed the text. */
    virtual void changed();

private:
    /* What the last change was: typing, and erasing, are undone in one step. */
    enum class Run : std::uint8_t { none, type, erase, forward_erase };
    struct Snapshot {
        std::string text;
        std::size_t caret = 0, mark = 0;
    };
    /* A line as it is shown: its bytes. */
    struct Line {
        std::size_t begin = 0, end = 0;
    };

    void insert(std::string_view text, Run run);
    void change(std::string text, std::size_t caret, Run run);
    void show_text(std::string text, std::size_t caret, std::size_t mark);
    bool step(Vector<Snapshot> &back, Vector<Snapshot> &forth);

    // The text as drawn has what is being composed, and a password is hidden.
    std::string plain() const;
    std::string shown() const;
    std::size_t to_shown(std::string_view plain, std::size_t at) const;
    std::size_t from_shown(std::string_view plain, std::size_t at) const;
    const Vector<Line> &lines(const TextBox &look);
    static std::size_t line_of(const Vector<Line> &lines, std::size_t at) noexcept;
    std::size_t index_at(Vec2 point);

    void move(std::size_t to, bool keep);
    void moved() noexcept;
    void vertical(int by, bool keep);
    void erase(std::size_t to, Run run);
    bool key(const ControlEvent &e);
    void take_composition();
    void scroll_to(float v);

    std::string text_, composing_;
    std::size_t caret_ = 0, mark_ = 0;    // (mark: the other end of the selection)
    std::size_t composing_cursor_ = 0;
    float scroll_ = 0.0f;
    float goal_ = -1.0f;                  // the x that Up and Down keep
    double seen_ = 0.0;                   // the caret blinks from here
    bool restart_ = false;                // ... which is the next frame that shows it
    bool follow_ = true;                  // scroll to the caret
    Run run_ = Run::none;
    Vector<Snapshot> undo_, redo_;
    Vector<Line> lines_;
    std::string lines_of_;
    float lines_width_ = -1.0f, lines_size_ = 0.0f;
    FontId lines_font_ = 0;
};

/* A number as a field shows it: `digits` after the point. */
std::string number_text(double value, int digits);

/* A number to type, or to step with the arrow keys. It calls `on_value`, not `on_change`. */
class NumberField : public Is<NumberField, TextInput> {
public:
    static constexpr const char *type = "NumberField";
    explicit NumberField(Ui &ui, double value = 0.0, double min = -1.0e15, double max = 1.0e15, double step = 1.0,
                         int digits = 0, std::function<void(double)> on_value = {});

    double min, max, step;
    int digits;
    std::function<void(double)> on_value;

    double value() const noexcept { return value_; }
    void set_value(double value);
    /* As the user does it. */
    virtual void choose(double value);
    /* `n` steps, as the arrow keys do. */
    void step_by(double n);

    void submit() override;
    bool on_event(const ControlEvent &e) override;
    void describe(Fields &f) override;

protected:
    std::string allowed(std::string_view text) const override;
    void changed() override;
    /* The fields in a file that every number field has. */
    void describe_number(Fields &f);
    /* Its text is its value again. */
    void show_value();

private:
    bool read();
    void write();
    double value_;
};

/* A NumberField with buttons for more and less, that repeat while they are held. */
class SpinBox : public Is<SpinBox, NumberField> {
public:
    static constexpr const char *type = "SpinBox";
    explicit SpinBox(Ui &ui, double value = 0.0, double min = 0.0, double max = 100.0, double step = 1.0,
                     int digits = 0, std::function<void(double)> on_value = {});

    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void gone() override;

private:
    void repeat_after(double seconds);
    void let_go();
    double side_ = 0.0;    // the button that is held: -1 or 1
    std::uint64_t timer_ = 0;
};

/* A number to drag sideways: `step` (its speed) for each pixel, ten times that with Shift, a
   tenth with Alt. A click, or Enter, lets the user type it instead. */
class DragNumber : public Is<DragNumber, NumberField> {
public:
    static constexpr const char *type = "DragNumber";
    explicit DragNumber(Ui &ui, double value = 0.0, double min = -1.0e15, double max = 1.0e15, double speed = 1.0,
                        int digits = 0, std::function<void(double)> on_value = {});

    std::string prefix, suffix;
    bool typing() const noexcept { return typing_; }
    /* The value, with what goes before and after it. */
    std::string shown_text() const { return prefix + number_text(value(), digits) + suffix; }
    void start_typing();

    void submit() override;
    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    void stop_typing();
    bool typing_ = false, dragged_ = false;
    double from_ = 0.0;    // the value when the drag began, and where that was
    float from_x_ = 0.0f;
};

/* An angle: kept in radians (`angle`), shown and dragged in degrees. */
class AngleField : public Is<AngleField, DragNumber> {
public:
    static constexpr const char *type = "AngleField";
    explicit AngleField(Ui &ui, double angle = 0.0, std::function<void(double)> on_angle = {});

    std::function<void(double)> on_angle;
    double angle() const noexcept;
    void set_angle(double angle);
    void choose(double value) override;
    void describe(Fields &f) override;
};

struct VectorOptions {
    double min = -1.0e15, max = 1.0e15, speed = 0.1;
    int digits = 2;
};

/* Several numbers in a row, such as a place: DragNumbers, up to four of them named. */
class VectorField : public Is<VectorField, HBox> {
public:
    static constexpr const char *type = "VectorField";
    explicit VectorField(Ui &ui, const Vector<double> &values = {},
                         std::function<void(const Vector<double> &)> on_change = {}, const VectorOptions &options = {});

    std::function<void(const Vector<double> &)> on_change;
    /* The DragNumbers inside it. */
    Vector<DragNumber *> fields() const;
    Vector<double> values() const;
    void set_values(const Vector<double> &values);
    void describe(Fields &f) override;

private:
    void fill(const Vector<double> &values, const VectorOptions &options);
};

}  // namespace finlet

#endif
