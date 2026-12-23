/* A small font made in memory, for the tests of text: every glyph is a box.
   1000 units an em, ascent 800, descent -200:
     H   600 wide: a box from 50 to 550, 700 high
     x   400 wide: a box from 50 to 350, 500 high
     space 300 wide
   A second font has only U+3042 (a full em, a box 800 high). */
#ifndef FINLET_TESTS_FONT_HPP
#define FINLET_TESTS_FONT_HPP

#include <cstdint>
#include <vector>

namespace test_font {

using Bytes = std::vector<std::uint8_t>;

struct Shape {
    std::uint16_t code;      // 0: the "missing" glyph
    std::uint16_t advance;
    std::int16_t left, right, top;   // top 0: empty
};

inline void put16(Bytes &b, int v) {
    b.push_back(static_cast<std::uint8_t>(v >> 8 & 0xff));
    b.push_back(static_cast<std::uint8_t>(v & 0xff));
}
inline void put32(Bytes &b, std::uint32_t v) {
    put16(b, static_cast<int>(v >> 16));
    put16(b, static_cast<int>(v & 0xffff));
}

/* `shapes`: the missing glyph first, then by code. */
inline Bytes make(const std::vector<Shape> &shapes) {
    int n = static_cast<int>(shapes.size());
    Bytes glyf, loca, hmtx;
    for (const Shape &s : shapes) {
        put32(loca, static_cast<std::uint32_t>(glyf.size()));
        put16(hmtx, s.advance);
        put16(hmtx, s.left);
        if (s.top == 0) continue;
        for (int v : {1, int(s.left), 0, int(s.right), int(s.top), 3, 0}) put16(glyf, v);   // one contour, last point 3
        for (int i = 0; i < 4; ++i) glyf.push_back(1);                                      // on the curve
        for (int v : {int(s.left), 0, s.right - s.left, 0}) put16(glyf, v);                 // x steps
        for (int v : {0, int(s.top), 0, -s.top}) put16(glyf, v);                            // y steps
    }
    put32(loca, static_cast<std::uint32_t>(glyf.size()));

    Bytes head, hhea, maxp, cmap;
    put32(head, 0x00010000);
    put32(head, 0);
    put32(head, 0);
    put32(head, 0x5F0F3CF5);
    put16(head, 0);
    put16(head, 1000);                                  // units an em
    for (int i = 0; i < 4; ++i) put32(head, 0);         // dates
    for (int v : {0, -200, 1000, 800, 0, 8, 2, 1, 0}) put16(head, v);   // box, style, sizes, long offsets
    put32(hhea, 0x00010000);
    for (int v : {800, -200, 0, 1000, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0}) put16(hhea, v);
    put16(hhea, n);
    put32(maxp, 0x00010000);
    put16(maxp, n);
    for (int i = 0; i < 13; ++i) put16(maxp, 0);

    int segments = n;                                    // one a character, and the end
    put16(cmap, 0);
    put16(cmap, 1);
    put16(cmap, 3);
    put16(cmap, 1);
    put32(cmap, 12);
    for (int v : {4, 16 + 8 * segments, 0, 2 * segments, 0, 0, 0}) put16(cmap, v);
    auto each = [&](auto value, int last) {
        for (int i = 1; i < n; ++i) put16(cmap, value(i));
        put16(cmap, last);
    };
    // (The search fields are of a power of two; a table this small needs only the first.)
    auto code = [&](int i) { return int(shapes[static_cast<std::size_t>(i)].code); };
    each(code, 0xffff);
    put16(cmap, 0);
    each(code, 0xffff);
    each([&](int i) { return i - code(i); }, 1);
    each([](int) { return 0; }, 0);
    // Fill in searchRange, entrySelector and rangeShift.
    int range = 2, selector = 0;
    while (range * 2 <= 2 * segments) {
        range *= 2;
        ++selector;
    }
    int fields[3] = {range, selector, 2 * segments - range};
    for (int i = 0; i < 3; ++i) {
        cmap[static_cast<std::size_t>(20 + 2 * i)] = static_cast<std::uint8_t>(fields[i] >> 8);
        cmap[static_cast<std::size_t>(21 + 2 * i)] = static_cast<std::uint8_t>(fields[i] & 0xff);
    }

    struct Table { const char *tag; const Bytes *data; };
    const Table tables[] = {{"cmap", &cmap}, {"glyf", &glyf}, {"head", &head}, {"hhea", &hhea},
                            {"hmtx", &hmtx}, {"loca", &loca}, {"maxp", &maxp}};
    Bytes out;
    put32(out, 0x00010000);
    for (int v : {7, 64, 2, 48}) put16(out, v);
    std::uint32_t at = 12 + 16 * 7;
    for (const Table &t : tables) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(t.tag[i]));
        put32(out, 0);
        put32(out, at);
        put32(out, static_cast<std::uint32_t>(t.data->size()));
        at += static_cast<std::uint32_t>((t.data->size() + 3) & ~std::size_t{3});
    }
    for (const Table &t : tables) {
        out.insert(out.end(), t.data->begin(), t.data->end());
        while (out.size() % 4) out.push_back(0);
    }
    return out;
}

inline Bytes latin() {
    return make({{0, 500, 50, 450, 700}, {' ', 300, 0, 0, 0}, {'H', 600, 50, 550, 700}, {'x', 400, 50, 350, 500}});
}
inline Bytes kana() { return make({{0, 500, 50, 450, 700}, {0x3042, 1000, 100, 900, 800}}); }

}  // namespace test_font

#endif
