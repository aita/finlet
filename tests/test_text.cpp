#include <cmath>
#include <string>
#include <vector>

#include "check.hpp"
#include "finlet/text.hpp"
#include "font.hpp"

using namespace finlet;

namespace {

/* The lines, with "|" between them. */
std::string joined(std::string_view text, const TextLines &lines) {
    std::string out;
    for (const TextLine &l : lines.lines) {
        if (&l != lines.lines.data()) out += '|';
        out += text.substr(l.begin, l.end - l.begin);
        if (l.ellipsis) out += "...";
    }
    return out;
}

/* Without a font a character is 0.55 of the size: at 20, 11 pixels. */
std::string wrap(std::string_view text, float width) {
    Fonts fonts;
    TextLines lines;
    fonts.lay_out(0, 20, text, {width, 0, 0}, lines);
    return joined(text, lines);
}

struct Source : GlyphSource {
    bool measure(char32_t c, float em, Box &box) override {
        if (c != U'\u2603') return false;
        box = {em * 0.5f, 1, -4, 3, 4};
        return true;
    }
    bool draw(char32_t, float, const Box &box, std::uint8_t *coverage) override {
        for (int i = 0; i < box.width * box.height; ++i) coverage[i] = 200;
        return true;
    }
};

}  // namespace

TEST(utf8_steps) {
    std::string_view s = "a\xC3\xA9\xE3\x81\x82\xF0\x9F\x98\x80";
    std::size_t i = 0;
    CHECK_EQ(next_code_point(s, i), U'a');
    CHECK_EQ(next_code_point(s, i), 0xE9);
    CHECK_EQ(next_code_point(s, i), 0x3042);
    CHECK_EQ(next_code_point(s, i), 0x1F600);
    CHECK_EQ(i, s.size());
    CHECK_EQ(previous_offset(s, 10), 6);
    CHECK_EQ(previous_offset(s, 6), 3);
    CHECK_EQ(previous_offset(s, 3), 1);
    CHECK_EQ(previous_offset(s, 1), 0);
    CHECK_EQ(previous_offset(s, 0), 0);
    CHECK_EQ(next_offset(s, 1), 3);
    CHECK_EQ(next_offset(s, 10), 10);
}

TEST(utf8_malformed_bytes_are_one_character_each) {
    for (std::string_view s : {"\xFF", "\x80", "\xC0\xAF", "\xED\xA0\x80", "\xE3\x81", "\xF5\x80\x80\x80"}) {
        std::size_t i = 0, count = 0;
        while (i < s.size()) {
            CHECK_EQ(next_code_point(s, i), 0xFFFD);
            ++count;
        }
        CHECK_EQ(count, s.size());
        for (std::size_t k = s.size(); k > 0; --k) CHECK_EQ(previous_offset(s, k), k - 1);
    }
}

TEST(text_breaks_at_spaces) {
    CHECK(wrap("one two three", 80) == "one two|three");
    CHECK(wrap("one   two", 40) == "one|two");
    CHECK(wrap("one two", 77) == "one two");
    CHECK(wrap("a\n\nb", 80) == "a||b");
    CHECK(wrap("  ab", 80) == "  ab");
    CHECK(wrap("ab  ", 80) == "ab");
}

TEST(text_breaks_a_word_that_is_too_wide) {
    CHECK(wrap("abcdefgh", 33) == "abc|def|gh");
    CHECK(wrap("a bcdef", 33) == "a|bcd|ef");
    CHECK(wrap("abcde f", 33) == "abc|de|f" || wrap("abcde f", 33) == "abc|de f");
    CHECK(wrap("abc", 1) == "a|b|c");
}

TEST(text_breaks_beside_cjk_characters) {
    CHECK(wrap("\u65E5\u672C\u8A9E", 22) == "\u65E5\u672C|\u8A9E");
    CHECK(wrap("\u65E5\u672C\u3002", 22) == "\u65E5|\u672C\u3002");     // a full stop starts no line
    CHECK(wrap("\u65E5\u300C\u672C", 22) == "\u65E5|\u300C\u672C");     // a bracket ends none
    CHECK(wrap("ab\u65E5cd", 33) == "ab\u65E5|cd");
}

TEST(text_sizes) {
    Fonts fonts;
    TextLines t;
    fonts.lay_out(0, 20, "ab\nabcd", {}, t);
    CHECK_NEAR(t.size.x, 44, 1e-3);
    CHECK_NEAR(t.size.y, 45, 1e-3);
    fonts.lay_out(0, 20, "", {}, t);
    CHECK(t.lines.empty());
    CHECK_EQ(t.size.y, 0);
}

TEST(text_that_does_not_fit_ends_with_an_ellipsis) {
    Fonts fonts;
    TextLines t;
    auto fit = [&](std::string_view s, TextLimits limits) {
        fonts.lay_out(0, 20, s, limits, t);
        return joined(s, t);
    };
    CHECK(fit("Hello world", {0, 66, 0}) == "Hello...");
    CHECK(fit("Hello world", {0, 77, 0}) == "Hello...");      // no space before it
    CHECK(fit("Hello", {0, 55, 0}) == "Hello");
    CHECK(fit("Hello", {0, 5, 0}) == "...");
    CHECK(fit("one two three four", {77, 77, 45}) == "one two|three...");
    CHECK(fit("one two three four", {77, 77, 1}) == "one tw...");
    CHECK_NEAR(t.lines[0].width, 77, 1e-3);
    CHECK(fit("a\nb", {0, 0, 20}) == "a...");
}

TEST(a_font_is_read) {
    Fonts fonts;
    CHECK_EQ(fonts.add({}), 0);
    std::vector<std::uint8_t> junk(100, 7);
    CHECK_EQ(fonts.add(junk), 0);
    FontId f = fonts.add(test_font::latin());
    CHECK(f != 0);
    CHECK_EQ(fonts.default_font(), f);
    FontMetrics m = fonts.metrics(f);
    CHECK_NEAR(m.ascent, 0.8, 1e-5);
    CHECK_NEAR(m.descent, 0.2, 1e-5);
    CHECK_NEAR(m.cap_height, 0.7, 1e-5);
    CHECK_NEAR(m.x_height, 0.5, 1e-5);
    CHECK_NEAR(fonts.width(f, 20, "Hx H"), 12 + 8 + 6 + 12, 1e-5);
    CHECK_NEAR(fonts.width(f, 16, "H"), 10, 1e-5);             // 9.6, on whole pixels
    CHECK_NEAR(fonts.width(f, 20, "\t"), 24, 1e-5);
    CHECK_NEAR(fonts.width(f, 20, "\n\x01"), 0, 1e-5);
    CHECK_NEAR(fonts.baseline(f, 20), 16, 1e-4);
    CHECK_EQ(fonts.offset_at(f, 20, "HxH", 5), 0);
    CHECK_EQ(fonts.offset_at(f, 20, "HxH", 7), 1);
    CHECK_EQ(fonts.offset_at(f, 20, "HxH", 17), 2);
    CHECK_EQ(fonts.offset_at(f, 20, "HxH", 100), 3);
}

TEST(fonts_are_found_by_name_and_removed) {
    Fonts fonts;
    Styles styles;
    FontId a = fonts.add(test_font::latin()), b = fonts.add(test_font::kana());
    StyleName mono = styles.name("mono");
    fonts.set_family(mono, b);
    CHECK_EQ(fonts.find({}), a);
    CHECK_EQ(fonts.find({mono, 0}), b);
    CHECK_EQ(fonts.find({styles.name("other"), 0}), a);
    CHECK_EQ(fonts.find({{}, b}), b);
    CHECK(fonts.remove(b));
    CHECK(!fonts.remove(b));
    CHECK_EQ(fonts.find({mono, 0}), a);
    CHECK_EQ(fonts.add(test_font::kana()), 3);
}

TEST(a_missing_character_comes_from_a_fallback) {
    Fonts fonts;
    FontId a = fonts.add(test_font::latin()), b = fonts.add(test_font::kana());
    std::string_view ka = "\u3042";
    CHECK_NEAR(fonts.width(a, 20, ka), 10, 1e-5);     // the missing glyph
    FontId list[] = {b};
    fonts.set_fallbacks(list);
    CHECK_NEAR(fonts.width(a, 20, ka), 20, 1e-5);
    Source source;
    std::string_view snow = "\u2603";
    CHECK_NEAR(fonts.width(a, 32, snow), 16, 1e-5);   // still missing
    fonts.set_glyph_source(&source);
    CHECK_NEAR(fonts.width(a, 32, snow), 16, 1e-5);
    DrawList dl;
    fonts.draw(dl, a, 32, snow, vec2(0, 20), rgba8(255, 255, 255));
    CHECK_EQ(dl.vertices().size(), 4);
    CHECK_NEAR(dl.vertices()[0].pos.x, 1, 1e-5);
    CHECK_NEAR(dl.vertices()[0].pos.y, 16, 1e-5);
}

TEST(a_glyph_source_without_fonts) {
    Fonts fonts;
    Source source;
    std::string_view snow = "\u2603";
    CHECK_NEAR(fonts.width(0, 20, snow), 11, 1e-5);
    fonts.set_glyph_source(&source);
    CHECK_NEAR(fonts.width(0, 20, snow), 10, 1e-5);
    CHECK_NEAR(fonts.width(0, 20, "a"), 11, 1e-5);    // which it lacks
    DrawList dl;
    CHECK_NEAR(fonts.draw(dl, 0, 20, snow, vec2(0, 20), rgba8(255, 255, 255)), 10, 1e-5);
    CHECK_EQ(dl.vertices().size(), 4);
    fonts.set_glyph_source(nullptr);
    CHECK_NEAR(fonts.width(0, 20, snow), 11, 1e-5);
}

TEST(text_is_drawn_from_the_atlas) {
    Fonts fonts;
    FontId f = fonts.add(test_font::latin());
    fonts.begin_frame();
    DrawList dl;
    float end = fonts.draw(dl, f, 20, "H x", vec2(10.3f, 30), rgba8(255, 0, 0));
    CHECK_NEAR(end, 10.3 + 26, 1e-3);
    CHECK_EQ(dl.commands().size(), 1);
    CHECK_EQ(dl.vertices().size(), 8);                // the space draws nothing
    const Vertex &v = dl.vertices()[0];
    CHECK_NEAR(v.pos.x, 11, 1e-3);                    // from 0.05 em, on whole pixels
    CHECK_NEAR(v.pos.y, 16, 1.001);                   // 0.7 em over the baseline (rounded outwards)
    Vector<TextureRequest> requests;
    fonts.end_frame(requests);
    CHECK_EQ(requests.size(), 1);
    const TextureRequest &r = requests[0];
    CHECK(r.kind == TextureRequest::Kind::create && r.format == TextureFormat::a8);
    CHECK(r.id == dl.commands()[0].texture);
    // The middle of the H's box is full.
    auto px = static_cast<std::size_t>((v.uv.x + dl.vertices()[2].uv.x) * 0.5f * float(r.width));
    auto py = static_cast<std::size_t>((v.uv.y + dl.vertices()[2].uv.y) * 0.5f * float(r.height));
    CHECK_EQ(r.pixels[py * r.row_bytes + px], 255);

    // The same glyphs again change nothing; a new size does.
    fonts.begin_frame();
    requests.clear();
    fonts.draw(dl, f, 20, "Hx", vec2(0, 30), rgba8(255, 0, 0));
    fonts.end_frame(requests);
    CHECK(requests.empty());
    fonts.draw(dl, f, 30, "H", vec2(0, 30), rgba8(255, 0, 0));
    fonts.end_frame(requests);
    CHECK_EQ(requests.size(), 1);
    CHECK(requests[0].kind == TextureRequest::Kind::update);
    fonts.forget_textures();
    requests.clear();
    fonts.end_frame(requests);
    CHECK(requests.size() == 1 && requests[0].kind == TextureRequest::Kind::create);
}

TEST(text_is_as_sharp_as_the_screen) {
    Fonts fonts;
    FontId f = fonts.add(test_font::latin());
    DrawList dl;
    fonts.draw(dl, f, 20, "H", vec2(0, 30), rgba8(0, 0, 0), 1.0f, 2.0f);
    fonts.draw(dl, f, 20, "H", vec2(0, 30), rgba8(0, 0, 0), 2.0f, 1.0f);
    auto v = dl.vertices();
    CHECK_NEAR(v[2].uv.x - v[0].uv.x, v[6].uv.x - v[4].uv.x, 1e-6);      // the same glyph, for 40 pixels
    CHECK_NEAR((v[2].pos.x - v[0].pos.x) * 2, v[6].pos.x - v[4].pos.x, 1e-4);
    CHECK_NEAR(v[2].pos.y - v[0].pos.y, 14, 0.501);
    // Text beyond the biggest glyphs stretches them.
    fonts.draw(dl, f, 1000, "H", vec2(0, 900), rgba8(0, 0, 0));
    v = dl.vertices();
    CHECK_NEAR(v[10].pos.x - v[8].pos.x, 500, 5);
    // Nothing is made for text outside the clip.
    std::size_t before = v.size();
    dl.push_clip(rect(0, 0, 10, 10));
    fonts.draw(dl, f, 20, "H", vec2(5000, 5), rgba8(0, 0, 0));
    CHECK_EQ(dl.vertices().size(), before);
}

TEST(old_glyphs_give_up_their_room) {
    Fonts fonts;
    FontId f = fonts.add(test_font::latin());
    DrawList dl;
    Vector<TextureRequest> requests;
    for (int i = 0; i < 1500; ++i) {
        fonts.begin_frame();
        dl.clear();
        requests.clear();
        fonts.draw(dl, f, 100.0f + static_cast<float>(i) * 0.125f, "Hx", vec2(0, 300), rgba8(0, 0, 0));
        CHECK_EQ(dl.vertices().size(), 8);
        fonts.end_frame(requests);
    }
    CHECK_EQ(fonts.pages(), 8);
}

TEST(a_box_of_text_is_aligned) {
    Fonts fonts;
    FontId f = fonts.add(test_font::latin());
    TextLines t;
    fonts.lay_out(f, 20, "H\nHH", {}, t);
    DrawList dl;
    fonts.draw(dl, f, 20, "H\nHH", t, rect(0, 0, 100, 100), TextAlign::end, TextAlign::center, rgba8(0, 0, 0));
    auto v = dl.vertices();
    CHECK_EQ(v.size(), 12);
    CHECK_NEAR(v[0].pos.x, 89, 1e-3);
    CHECK_NEAR(v[4].pos.x, 77, 1e-3);
    CHECK_NEAR(v[4].pos.y - v[0].pos.y, 25, 1e-3);
    CHECK_NEAR(v[0].pos.y, std::round(27.5f + 16) - 14, 1.001);
}
