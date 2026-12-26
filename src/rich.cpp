#include "finlet/rich.hpp"

#include <algorithm>
#include <cmath>

#include "finlet/form.hpp"

namespace finlet {

namespace {

constexpr std::size_t none = static_cast<std::size_t>(-1);
constexpr const char *align_names[] = {"left", "center", "right"};
constexpr const char *underline_names[] = {"none", "line", "wavy"};

bool same(const std::optional<Color> &a, const std::optional<Color> &b) noexcept {
    return a.has_value() == b.has_value() && (!a || equal(StyleValue(*a), StyleValue(*b)));
}
bool blank(char32_t c) noexcept { return c == U' ' || c == U'\t'; }

/* Where the mark that ends what begins at `from` is, or npos. */
std::size_t closing(std::string_view s, std::size_t from, std::string_view mark) {
    for (std::size_t i = from; i + mark.size() <= s.size(); ++i) {
        if (s[i] == '\\' && mark != "`") {
            ++i;
            continue;
        }
        if (s.substr(i, mark.size()) != mark) continue;
        // (Not a half of "**", and nothing that a space comes before: 2 * 3 * 4.)
        if (mark == "*" && i + 1 < s.size() && s[i + 1] == '*') {
            ++i;
            continue;
        }
        if (i > from && !blank(static_cast<unsigned char>(s[i - 1]))) {
            // (***both***: the last of the marks closes the outer one.)
            while (mark == "**" && i + 2 < s.size() && s[i + 2] == '*') ++i;
            return i;
        }
    }
    return s.npos;
}

void parse(std::string_view s, const TextSpan &as_now, Vector<TextSpan> &out) {
    TextSpan plain = as_now;
    const auto flush = [&] {
        if (!plain.text.empty()) out.push_back(plain);
        plain.text.clear();
    };
    const auto inside = [&](std::string_view part, void (*change)(TextSpan &)) {
        flush();
        TextSpan how = as_now;
        change(how);
        parse(part, how, out);
    };
    struct Mark {
        std::string_view text;
        void (*change)(TextSpan &);
    };
    static constexpr Mark marks[] = {
        {"**", [](TextSpan &t) { t.bold = true; }},
        {"__", [](TextSpan &t) { t.underline = Underline::line; }},
        {"~~", [](TextSpan &t) { t.strike = true; }},
        {"*", [](TextSpan &t) { t.italic = true; }},
    };
    for (std::size_t i = 0; i < s.size();) {
        const char c = s[i];
        if (c == '\\' && i + 1 < s.size() && std::string_view("\\*_~`[]()").find(s[i + 1]) != std::string_view::npos) {
            plain.text += s[i + 1];
            i += 2;
            continue;
        }
        if (c == '`') {
            if (const std::size_t end = s.find('`', i + 1); end != s.npos && end > i + 1) {
                flush();
                TextSpan code = as_now;
                code.code = true;
                code.text = s.substr(i + 1, end - i - 1);
                out.push_back(std::move(code));
                i = end + 1;
                continue;
            }
        }
        if (c == '[' && as_now.link.empty()) {
            const std::size_t end = s.find("](", i + 1);
            const std::size_t last = end == s.npos ? s.npos : s.find(')', end + 2);
            if (last != s.npos && end > i + 1 && last > end + 2) {
                flush();
                TextSpan link = as_now;
                link.link = s.substr(end + 2, last - end - 2);
                parse(s.substr(i + 1, end - i - 1), link, out);
                i = last + 1;
                continue;
            }
        }
        bool found = false;
        for (const Mark &m : marks) {
            if (s.substr(i, m.text.size()) != m.text) continue;
            const std::size_t from = i + m.text.size();
            if (from >= s.size() || blank(static_cast<unsigned char>(s[from]))) continue;
            const std::size_t end = closing(s, from, m.text);
            if (end == s.npos) continue;
            inside(s.substr(from, end - from), m.change);
            i = end + m.text.size();
            found = true;
            break;
        }
        if (found) continue;
        // (A mark that ends nowhere is all text, not its first character alone.)
        const std::size_t many = s.substr(i, 2) == "**" || s.substr(i, 2) == "__" || s.substr(i, 2) == "~~" ? 2 : 1;
        plain.text += s.substr(i, many);
        i += many;
    }
    flush();
}

}  // namespace

bool operator==(const TextSpan &a, const TextSpan &b) noexcept {
    return a.text == b.text && a.bold == b.bold && a.italic == b.italic && a.code == b.code && a.strike == b.strike &&
           a.underline == b.underline && same(a.color, b.color) && same(a.background, b.background) &&
           same(a.underline_color, b.underline_color) && a.size == b.size && a.family == b.family && a.link == b.link;
}

Vector<TextSpan> parse_markup(std::string_view markup) {
    Vector<TextSpan> out;
    parse(markup, {}, out);
    return out;
}

RichText::RichText(Ui &ui, std::string_view markup) : Is(ui, LayoutKind::place, "RichText") {
    control().set_cursor(Cursor::pointer);    // (of its links: nothing else is under the pointer)
    set_markup(markup);
}

void RichText::set_markup(std::string_view markup) {
    if (markup == markup_ && !markup.empty()) return;
    Vector<TextSpan> spans = parse_markup(markup);
    markup_ = markup;
    spans_ = std::move(spans);
    changed();
}
void RichText::set_spans(Vector<TextSpan> spans) {
    if (markup_.empty() && spans == spans_) return;
    markup_.clear();
    spans_ = std::move(spans);
    changed();
}
void RichText::changed() {
    over_ = current_ = none;
    laid_out_ = false;
    control().set_focusable(next_link(none, 1) != none);
    mark();
}
std::string RichText::text() const {
    std::string all;
    for (const TextSpan &s : spans_) all += s.text;
    return all;
}

void RichText::lay_out(std::optional<float> width) {
    const TextBox how = look();
    const float room = width ? std::max(*width, 1.0f) : -1.0f;
    if (laid_out_ && room == for_width_ && how.font == for_look_.font && how.size == for_look_.size) return;
    laid_out_ = true;
    for_width_ = room;
    for_look_ = how;
    pieces_.clear();
    rows_.clear();
    looks_.clear();
    const Fonts &fonts = ui().fonts();
    for (const TextSpan &s : spans_) {
        Look l{how.font, s.size > 0.0f ? s.size : how.size, false};
        FontId own = 0;
        if (!s.family.empty()) own = ui().font_family(s.family);
        else if (s.code) own = ui().font_family("monospace");
        else if (s.bold && s.italic) own = ui().font_family("bold italic");
        else if (s.italic) own = ui().font_family("italic");
        if (!own && s.bold && s.family.empty() && !s.code) own = ui().font_family("bold");
        if (own) l.font = own;
        l.twice = s.bold && (!own || s.code || !s.family.empty());
        looks_.push_back(l);
    }

    // A word, which may go through several spans, and the spaces before it.
    Vector<Piece> gap, word;
    float gap_width = 0.0f, word_width = 0.0f, x = 0.0f;
    Row row;
    const auto end_row = [&] {
        row.end = pieces_.size();
        row.width = x;
        for (std::size_t i = row.begin; i < row.end; ++i) {
            const Look &l = looks_[pieces_[i].span];
            row.size = std::max(row.size, l.size);
            row.baseline = std::max(row.baseline, fonts.baseline(l.font, l.size));
        }
        if (row.begin == row.end) {
            row.size = how.size;
            row.baseline = fonts.baseline(how.font, how.size);
        }
        rows_.push_back(row);
        row = {pieces_.size(), pieces_.size(), 0.0f, 0.0f, 0.0f, 0.0f};
        x = 0.0f;
    };
    const auto extend = [](Vector<Piece> &list, const Piece &p) {
        if (!list.empty() && list.back().span == p.span && list.back().end == p.begin) {
            list.back().end = p.end;
            list.back().width += p.width;
        } else {
            list.push_back(p);
        }
    };
    const auto place = [&](const Vector<Piece> &list) {
        for (Piece p : list) {
            p.x = x;
            x += p.width;
            if (pieces_.size() > row.begin) extend(pieces_, p);
            else pieces_.push_back(p);
        }
    };
    const auto put_word = [&] {
        if (word.empty()) return;
        constexpr float slack = 1.0e-3f;
        const bool first = pieces_.size() == row.begin;
        if (room > 0.0f && !first && x + gap_width + word_width > room + slack) {
            end_row();
            gap.clear();    // (the spaces at a break belong to no line)
            gap_width = 0.0f;
        }
        place(gap);
        if (room > 0.0f && x + word_width > room + slack) {
            // Too wide alone: between any two characters.
            for (const Piece &p : word) {
                const std::string_view s = spans_[p.span].text;
                for (std::size_t i = p.begin; i < p.end;) {
                    const std::size_t next = next_offset(s, i);
                    const float w = fonts.width(looks_[p.span].font, looks_[p.span].size, s.substr(i, next - i));
                    if (x > 0.0f && x + w > room + slack) end_row();
                    place({Piece{p.span, i, next, 0.0f, w}});
                    i = next;
                }
            }
        } else {
            place(word);
        }
        gap.clear();
        word.clear();
        gap_width = word_width = 0.0f;
    };
    char32_t last = 0;
    for (std::size_t k = 0; k < spans_.size(); ++k) {
        const std::string_view s = spans_[k].text;
        for (std::size_t i = 0; i < s.size();) {
            const std::size_t at = i;
            const char32_t c = next_code_point(s, i);
            if (c == U'\n') {
                put_word();
                gap.clear();
                gap_width = 0.0f;
                end_row();
                last = 0;
                continue;
            }
            const float w = fonts.width(looks_[k].font, looks_[k].size, s.substr(at, i - at));
            const Piece one{k, at, i, 0.0f, w};
            if (blank(c)) {
                put_word();
                extend(gap, one);
                gap_width += w;
                last = 0;
                continue;
            }
            if (last && breaks_between(last, c)) put_word();
            extend(word, one);
            word_width += w;
            last = c;
        }
    }
    put_word();
    end_row();
    size_ = {};
    float top = 0.0f;
    for (Row &r : rows_) {
        r.top = top;
        size_.x = std::max(size_.x, r.width);
        size_.y = top + r.size;
        top += r.size * leading;
    }
}

Vec2 RichText::measure(std::optional<float> width) {
    lay_out(width);
    return vec2(0.0f, size_.y);    // (as a Label that wraps: no width of its own)
}

std::size_t RichText::span_at(Vec2 point) {
    const basic::Rect in = inner();
    lay_out(in.w);
    const auto at = finlet::as<basic::Vec2>(point);
    for (const Row &r : rows_) {
        const float y = static_cast<float>(at.y) - in.y - r.top;
        if (y < -r.size * 0.125f || y > r.size * 1.125f) continue;
        const float free = in.w - r.width;
        const float x = static_cast<float>(at.x) - in.x - (align == TextAlign::start ? 0.0f : align == TextAlign::center ? free * 0.5f : free);
        for (std::size_t i = r.begin; i < r.end; ++i)
            if (x >= pieces_[i].x && x < pieces_[i].x + pieces_[i].width) return pieces_[i].span;
    }
    return none;
}
const std::string *RichText::link_at(Vec2 point) {
    const std::size_t i = alive() ? span_at(point) : none;
    return i != none && !spans_[i].link.empty() ? &spans_[i].link : nullptr;
}
bool RichText::hit(Vec2 point) {
    if (!link_at(point)) return false;
    over_ = span_at(point);
    return true;
}
/* (Spans beside each other with the same link are one.) */
std::size_t RichText::next_link(std::size_t from, int by) const noexcept {
    const auto count = static_cast<std::ptrdiff_t>(spans_.size());
    std::ptrdiff_t i = from == none ? (by > 0 ? -1 : count) : static_cast<std::ptrdiff_t>(from);
    const std::string &here = from == none ? std::string() : spans_[from].link;
    bool beside = from != none;
    for (i += by; i >= 0 && i < count; i += by) {
        const std::string &link = spans_[static_cast<std::size_t>(i)].link;
        if (beside && link == here) continue;
        beside = false;
        if (!link.empty()) return static_cast<std::size_t>(i);
    }
    return none;
}
void RichText::follow(const std::string &link) {
    const std::string copy = link;    // (what hears it may change the text)
    if (on_link) call(on_link, copy);
    else if (ui().platform()) ui().platform()->open_url(copy);
}

bool RichText::on_event(const ControlEvent &e) {
    if (e.kind == ControlEventKind::down || e.kind == ControlEventKind::up) return e.button == PointerButton::left;
    if (e.kind == ControlEventKind::click && e.button == PointerButton::left) {
        if (const std::string *link = link_at(e.pos)) follow(*link);
        return true;
    }
    if (e.kind == ControlEventKind::focus) {
        if (current_ == none) current_ = next_link(none, 1);
        return true;
    }
    if (e.kind == ControlEventKind::confirm && current_ != none) {
        follow(spans_[current_].link);
        return true;
    }
    if (e.kind == ControlEventKind::key && (e.key == Key::left || e.key == Key::right)) {
        const std::size_t next = next_link(current_, e.key == Key::right ? 1 : -1);
        if (next == none) return false;
        current_ = next;
        return true;
    }
    return false;
}

void RichText::paint(Painter &p) {
    p.box(control(), bounds());
    const basic::Rect in = inner();
    lay_out(in.w);
    const TextBox how = look(), link_look = look("link");
    const Color code_back = color("background", rgba8(0, 0, 0, 0), "code");
    const StateMask states = control().states();
    const bool hovered = (states & state::hover) != 0, focused = (states & state::focus) != 0;
    const Fonts &fonts = ui().fonts();
    // The span's whole link, also where its text looks different.
    const auto of_link = [this](std::size_t link, std::size_t span) {
        if (link >= spans_.size() || spans_[span].link.empty() || spans_[link].link != spans_[span].link) return false;
        for (std::size_t i = std::min(link, span); i < std::max(link, span); ++i)
            if (spans_[i].link != spans_[span].link) return false;
        return true;
    };
    for (const Row &r : rows_) {
        const float free = in.w - r.width;
        const float left = in.x + (align == TextAlign::start ? 0.0f : align == TextAlign::center ? free * 0.5f : free);
        const float top = in.y + r.top, base = top + r.baseline;
        if (p.clipped_away(rect(left, top - r.size * 0.25f, r.width, r.size * 1.5f))) continue;
        for (std::size_t i = r.begin; i < r.end; ++i) {
            const Piece &piece = pieces_[i];
            const TextSpan &s = spans_[piece.span];
            const Look &l = looks_[piece.span];
            const float x = left + piece.x, pad = l.size * 0.125f;
            const float over = base - fonts.baseline(l.font, l.size) - pad, high = l.size + 2.0f * pad;
            if (s.background) p.fill_rect(rect(x, over, piece.width, high), *s.background);
            else if (s.code) p.fill_rect(rect(x - 2.0f, over, piece.width + 4.0f, high), code_back, 3.0f);
        }
        for (std::size_t i = r.begin; i < r.end; ++i) {
            const Piece &piece = pieces_[i];
            const TextSpan &s = spans_[piece.span];
            const Look &l = looks_[piece.span];
            const Color ink = s.color ? *s.color : s.link.empty() ? how.color : link_look.color;
            const std::string_view words = std::string_view(s.text).substr(piece.begin, piece.end - piece.begin);
            const float x = left + piece.x;
            // A bold font often has no Han characters or kana: those are made bold here.
            float at = x;
            for (std::size_t from = 0; from < words.size();) {
                std::size_t to = from;
                bool twice = l.twice, first = true;
                while (to < words.size()) {
                    std::size_t next = to;
                    const char32_t c = next_code_point(words, next);
                    const bool thin = l.twice || (s.bold && !blank(c) && !fonts.has(l.font, c));
                    if (!first && thin != twice) break;
                    twice = thin;
                    first = false;
                    to = next;
                }
                const std::string_view part = words.substr(from, to - from);
                const float after = p.text(l.font, l.size, part, vec2(at, base), ink);
                if (twice) p.text(l.font, l.size, part, vec2(at + std::max(l.size / 24.0f, 0.5f), base), ink);
                at = after;
                from = to;
            }
            const float line = std::max(1.0f, std::nearbyint(l.size / 14.0f));
            const Color under = s.underline_color ? *s.underline_color : ink;
            const float under_y = base + l.size * 0.12f;
            if (s.underline == Underline::wavy) {
                // Up and down once in 6 pixels, from one place of the row on, so that pieces meet.
                const float high = std::max(1.0f, l.size * 0.08f);
                Vector<Vec2> wave;
                const float end = x + piece.width;
                for (float v = x;; v = std::min(v + 1.0f, end)) {
                    const float phase = (v - left) * (2.0f * 3.14159265f / 6.0f);
                    wave.push_back(vec2(v, under_y + high + std::sin(phase) * high));
                    if (v >= end) break;
                }
                p.polyline(wave, 1.0f, under);
            } else if (s.underline == Underline::line || (hovered && of_link(over_, piece.span)) ||
                       (focused && of_link(current_, piece.span))) {
                p.fill_rect(rect(x, under_y, piece.width, line), under);
            }
            if (s.strike) p.fill_rect(rect(x, base - fonts.metrics(l.font).x_height * l.size * 0.55f, piece.width, line), ink);
        }
    }
    p.focus_ring(control(), bounds());
}

void RichText::describe(Fields &f) {
    std::string markup = markup_;
    f.text("markup", markup);
    f.choice("align", align, align_names);
    if (f.single()) {
        if (f.reading() && markup != markup_) set_markup(markup);
        return;
    }
    f.leave_out("focusable");    // (its links say so)
    Vector<TextSpan> spans;
    if (f.reading() || markup_.empty())
        f.objects("spans", spans_.size(), [&](std::size_t i, Fields &one) {
            TextSpan s;
            if (!one.reading()) s = spans_[i];
            one.text("text", s.text);
            one.flag("bold", s.bold);
            one.flag("italic", s.italic);
            one.flag("code", s.code);
            one.flag("strike", s.strike);
            one.choice("underline", s.underline, underline_names);
            const auto own_color = [&one](std::string_view field, std::optional<Color> &c) {
                if (one.reading() ? !one.has(field) : !c) return;
                Color v = c.value_or(rgba8(0, 0, 0));
                one.color(field, v);
                c = v;
            };
            own_color("color", s.color);
            own_color("background", s.background);
            own_color("underline_color", s.underline_color);
            one.number("size", s.size);
            one.text("family", s.family);
            one.text("link", s.link);
            if (one.reading()) spans.push_back(std::move(s));
        });
    if (!f.reading()) return;
    set_markup(markup);
    if (!spans.empty()) set_spans(std::move(spans));
}

}  // namespace finlet
