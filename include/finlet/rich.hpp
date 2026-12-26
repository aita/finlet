/*
 * RichText: a text whose parts look different, with links in it.
 *
 *     auto &text = box.add<finlet::RichText>("Some **bold** words, and [a link](https://example.com)");
 *     text.set_spans({{.text = "wrong", .underline = finlet::Underline::wavy, .underline_color = red}});
 *
 * See widgets.hpp for the other widgets.
 */
#ifndef FINLET_RICH_HPP
#define FINLET_RICH_HPP

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "finlet/widgets.hpp"

namespace finlet {

enum class Underline : std::uint8_t { none, line, wavy };

/* A part of a text that looks the same all through. What it does not say is as the widget's style has it. */
struct TextSpan {
    std::string text = {};
    bool bold = false, italic = false;
    bool code = false;    // in the system's font for code, on the style's part "code"
    bool strike = false;
    Underline underline = Underline::none;
    std::optional<Color> color = {}, background = {}, underline_color = {};
    float size = 0.0f;    // 0: the style's
    std::string family = {};   // a font's name (Fonts::set_family); "": the style's, or what `bold`, `italic` and `code` say
    std::string link = {};     // what a click on it gives to `on_link`

    friend bool operator==(const TextSpan &, const TextSpan &) noexcept;
};

/* A text with marks as spans: **bold**, *italic*, __underlined__, ~~struck out~~, `code` and [text](link).
   A backslash before a mark makes it a character, and so does a mark without its end. */
Vector<TextSpan> parse_markup(std::string_view markup);

/* It breaks its lines where the room ends. Only its links take the pointer. With the focus, Left and Right go
   from link to link, and Enter follows one. */
class RichText : public Is<RichText, Widget> {
public:
    static constexpr const char *type = "RichText";
    explicit RichText(Ui &ui, std::string_view markup = {});

    TextAlign align = TextAlign::start;
    /* Without it, a link is opened as a URL. */
    std::function<void(const std::string &)> on_link;

    const std::string &markup() const noexcept { return markup_; }
    void set_markup(std::string_view markup);
    const Vector<TextSpan> &spans() const noexcept { return spans_; }
    /* (There is no markup then.) */
    void set_spans(Vector<TextSpan> spans);
    /* All of its text, without how it looks. */
    std::string text() const;
    /* The link at a point of it, or null. */
    const std::string *link_at(Vec2 point);
    /* As the user does it. */
    void follow(const std::string &link);

    Vec2 measure(std::optional<float> width) override;
    bool wraps() const override { return true; }
    bool hit(Vec2 point) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    /* A span, or the part of it that is on one line. */
    struct Piece {
        std::size_t span = 0, begin = 0, end = 0;
        float x = 0.0f, width = 0.0f;
    };
    struct Row {
        std::size_t begin = 0, end = 0;    // of the pieces
        float width = 0.0f, size = 0.0f, baseline = 0.0f;
        float top = 0.0f;
    };
    struct Look {
        FontId font = 0;
        float size = 0.0f;
        bool twice = false;    // no bold font: drawn twice, side by side
    };
    void changed();
    void lay_out(std::optional<float> width);
    std::size_t span_at(Vec2 point);
    std::size_t next_link(std::size_t from, int by) const noexcept;

    std::string markup_;
    Vector<TextSpan> spans_;
    Vector<Look> looks_;
    Vector<Piece> pieces_;
    Vector<Row> rows_;
    basic::Vec2 size_;
    bool laid_out_ = false;
    float for_width_ = -1.0f;
    TextBox for_look_;
    std::size_t over_ = static_cast<std::size_t>(-1), current_ = static_cast<std::size_t>(-1);    // links
};

}  // namespace finlet

#endif
