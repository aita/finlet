// Measuring text and breaking it into lines. (Fonts and glyphs: fonts.cpp.)
#include "finlet/text.hpp"

#include <algorithm>
#include <cmath>

namespace finlet {

namespace {

constexpr std::string_view dots = "\xE2\x80\xA6";   // "…"

bool continues(char c) noexcept { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

/* A character of a script written without spaces (CJK). */
bool is_wide(char32_t c) noexcept {
    return (c >= 0x2E80 && c <= 0x9FFF) ||      // radicals, kana, ideographs
           (c >= 0xAC00 && c <= 0xD7A3) ||      // hangul syllables
           (c >= 0xF900 && c <= 0xFAFF) ||      // compatibility ideographs
           (c >= 0xFE30 && c <= 0xFE4F) ||      // compatibility forms
           (c >= 0xFF00 && c <= 0xFF60) ||      // full-width forms
           (c >= 0xFFE0 && c <= 0xFFE6) ||
           (c >= 0x20000 && c <= 0x3FFFD);      // more ideographs
}

/* Characters that start no line: closing punctuation, marks, small kana. */
bool starts_no_line(char32_t c) noexcept {
    constexpr std::u32string_view all =
        U"、。，．・：；？！゛゜ヽヾゝゞ々ー’”）〕］｝〉》」』】〙〗｠»"
        U"ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶ"
        U",.:;?!)]}…‥〜～";
    return all.find(c) != all.npos;
}

/* Characters that end no line: opening brackets. */
bool ends_no_line(char32_t c) noexcept {
    constexpr std::u32string_view all = U"‘“（〔［｛〈《「『【〘〖｟«([{";
    return all.find(c) != all.npos;
}

bool is_blank(char c) noexcept { return c == ' ' || c == '\t'; }

}  // namespace

bool breaks_between(char32_t before, char32_t after) noexcept {
    return (is_wide(after) || is_wide(before)) && !starts_no_line(after) && !ends_no_line(before);
}

char32_t next_code_point(std::string_view s, std::size_t &i) noexcept {
    constexpr char32_t bad = 0xFFFD;
    auto first = static_cast<unsigned char>(s[i++]);
    if (first < 0x80) return first;
    int more = first >= 0xF5 ? 0 : first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC2 ? 1 : 0;
    if (more == 0) return bad;
    char32_t c = first & (0x3Fu >> more);
    std::size_t at = i;
    for (int k = 0; k < more; ++k, ++at) {
        if (at >= s.size() || !continues(s[at])) return bad;
        c = c << 6 | (static_cast<unsigned char>(s[at]) & 0x3Fu);
    }
    constexpr char32_t least[] = {0, 0x80, 0x800, 0x10000};
    if (c < least[more] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) return bad;
    i = at;
    return c;
}

std::size_t next_offset(std::string_view s, std::size_t i) noexcept {
    if (i >= s.size()) return s.size();
    next_code_point(s, i);
    return i;
}

std::size_t previous_offset(std::string_view s, std::size_t i) noexcept {
    i = std::min(i, s.size());
    if (i == 0) return 0;
    // The start of the character that ends here; a malformed byte is one of its own.
    for (std::size_t back = 1; back <= 4 && back <= i; ++back)
        if (!continues(s[i - back]))
            return next_offset(s, i - back) == i ? i - back : i - 1;
    return i - 1;
}

float Fonts::width(FontId font, float size, std::string_view text) const {
    float w = 0.0f;
    for (std::size_t i = 0; i < text.size();) w += advance(font, size, next_code_point(text, i));
    return w;
}

std::size_t Fonts::offset_at(FontId font, float size, std::string_view text, float x) const {
    float left = 0.0f;
    for (std::size_t i = 0; i < text.size();) {
        std::size_t next = i;
        float w = advance(font, size, next_code_point(text, next));
        if (x < left + w * 0.5f) return i;
        left += w;
        i = next;
    }
    return text.size();
}

TextLine Fonts::shortened(FontId font, float size, std::string_view text, TextLine line, float width,
                          bool force) const {
    constexpr float slack = 1.0e-3f;
    if (!force && (width <= 0.0f || line.width <= width + slack)) return line;
    float tail = Fonts::width(font, size, dots);
    if (width <= 0.0f) {
        line.width += tail;
        line.ellipsis = true;
        return line;
    }
    // The longest start that fits with the ellipsis, without the spaces at its end.
    float w = 0.0f;
    std::size_t end = line.begin;
    float end_width = 0.0f;
    for (std::size_t i = line.begin; i < line.end;) {
        bool blank = is_blank(text[i]);
        w += advance(font, size, next_code_point(text, i));
        if (blank) continue;
        if (w + tail > width + slack) break;
        end = i;
        end_width = w;
    }
    return {line.begin, end, end_width + tail, true};
}

void Fonts::lay_out(FontId font, float size, std::string_view text, const TextLimits &limits, TextLines &out) const {
    out.lines.clear();
    out.size = vec2(0.0f, 0.0f);
    if (text.empty() || !(size > 0.0f)) return;

    /* The pieces a line may break between, each with the spaces before it. */
    struct Piece {
        std::size_t gap = 0;     // where its spaces begin
        std::size_t begin = 0;
        std::size_t end = 0;
        float gap_width = 0.0f;
        float width = 0.0f;
    };
    auto add = [&](std::size_t begin, std::size_t end, float width) { out.lines.push_back({begin, end, width, false}); };

    auto wrapped = [&](std::size_t begin, std::size_t end) {
        TextLine line{begin, begin, 0.0f, false};
        bool first = true;    // (a paragraph's indentation stays)
        auto put = [&](const Piece &p) {
            float with = line.width + p.gap_width + p.width;
            if (with <= limits.wrap) {
                line.end = p.end;
                line.width = with;
                first = false;
                return;
            }
            TextLine next{p.begin, p.end, p.width, false};
            if (first) next = {p.gap, p.end, p.gap_width + p.width, false};
            else out.lines.push_back(line);
            first = false;
            if (next.width > limits.wrap) {
                // Too wide alone: cut between characters, at least one to a line.
                TextLine part{next.begin, next.begin, 0.0f, false};
                for (std::size_t i = next.begin; i < next.end;) {
                    float w = advance(font, size, next_code_point(text, i));
                    if (part.end > part.begin && part.width + w > limits.wrap) {
                        out.lines.push_back(part);
                        part = {part.end, part.end, 0.0f, false};
                    }
                    part.end = i;
                    part.width += w;
                }
                next = part;
            }
            line = next;
        };
        Piece piece{begin, begin, begin, 0.0f, 0.0f};
        char32_t last = 0;
        auto start = [&](std::size_t at) { piece = {at, at, at, 0.0f, 0.0f}; };
        for (std::size_t i = begin; i < end;) {
            std::size_t at = i;
            char32_t c = next_code_point(text, i);
            float w = advance(font, size, c);
            if (c == U' ' || c == U'\t') {
                if (piece.end > piece.begin) {
                    put(piece);
                    start(at);
                }
                piece.gap_width += w;
                piece.begin = piece.end = i;
                continue;
            }
            if (piece.end > piece.begin && breaks_between(last, c)) {
                put(piece);
                start(at);
            }
            piece.end = i;
            piece.width += w;
            last = c;
        }
        if (piece.end > piece.begin) put(piece);
        out.lines.push_back(line);
    };

    for (std::size_t begin = 0;;) {
        std::size_t end = std::min(text.find('\n', begin), text.size());
        if (limits.wrap > 0.0f) wrapped(begin, end);
        else add(begin, end, width(font, size, text.substr(begin, end - begin)));
        if (end == text.size()) break;
        begin = end + 1;
    }

    std::size_t count = out.lines.size();
    if (limits.height > 0.0f) {
        float more = std::floor((limits.height - size) / (size * leading) + 1.0e-3f);
        if (more < static_cast<float>(count - 1)) count = 1 + static_cast<std::size_t>(std::max(more, 0.0f));
    }
    bool dropped = count < out.lines.size();
    out.lines.resize(count);
    float widest = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        TextLine &line = out.lines[i];
        line = shortened(font, size, text, line, limits.width, dropped && i + 1 == count);
        widest = std::max(widest, line.width);
    }
    out.size = vec2(widest, size * leading * static_cast<float>(count - 1) + size);
}

void Fonts::draw(DrawList &list, FontId font, float size, std::string_view text, const TextLines &lines, Rect box_,
                 TextAlign x, TextAlign y, Color color, float zoom, float scale) {
    auto box = as<basic::Rect>(box_);
    auto place = [](TextAlign a, float room) {
        return a == TextAlign::start ? 0.0f : a == TextAlign::center ? room * 0.5f : room;
    };
    float top = box.y + place(y, box.h - float(lines.size.y) * zoom);
    float base = baseline(font, size) * zoom;
    for (const TextLine &line : lines.lines) {
        float left = box.x + place(x, box.w - line.width * zoom);
        std::string_view part = text.substr(line.begin, line.end - line.begin);
        float end = draw(list, font, size, part, vec2(left, top + base), color, zoom, scale);
        if (line.ellipsis) draw(list, font, size, dots, vec2(end, top + base), color, zoom, scale);
        top += size * leading * zoom;
    }
}

}  // namespace finlet
