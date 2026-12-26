/*
 * Text: fonts, how wide text is, how it breaks into lines, and its glyphs.
 *
 * Fonts holds the fonts of a program (TrueType and OpenType files) and the glyphs drawn
 * so far, in textures of its own (the atlas). One Fonts serves every window.
 *
 * Text is UTF-8, and a position in it a byte offset. It is set left to right, a glyph for
 * a code point, with no kerning or shaping: right-to-left and joined scripts are not
 * handled. An advance is a whole number of logical pixels, so the width of a text is the
 * sum of the widths of its parts. A code point that the font lacks comes from the first
 * fallback font that has it; the main font keeps the metrics. Malformed bytes show as
 * U+FFFD; control characters take no room, but a tab that of four spaces.
 *
 * A line has a slot as high as the text size, and the slots are `leading` sizes apart.
 *
 * Without any font, a program's GlyphSource draws everything. Without that too, a character
 * is 0.55 of the size wide and nothing is drawn.
 */
#ifndef FINLET_TEXT_HPP
#define FINLET_TEXT_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "finlet/draw.hpp"
#include "finlet/memory.hpp"
#include "finlet/style.hpp"
#include "finlet/types.hpp"

namespace finlet {

// ---- UTF-8 ----

/* The code point at byte i of `s` (U+FFFD for malformed bytes); i moves past it. */
char32_t next_code_point(std::string_view s, std::size_t &i) noexcept;
/* The offset of the character before (after) the one at i: 0 at the start, s.size() at the end. */
std::size_t previous_offset(std::string_view s, std::size_t i) noexcept;
std::size_t next_offset(std::string_view s, std::size_t i) noexcept;

// ---- lines ----

/* Whether a line may break between two characters that are no spaces: beside a CJK character, but not before
   closing punctuation and small kana, nor after an opening bracket. */
bool breaks_between(char32_t before, char32_t after) noexcept;

/* From one line to the next, in text sizes. */
inline constexpr float leading = 1.25f;

struct TextLine {
    std::size_t begin = 0;    // its bytes; the spaces at a break belong to no line
    std::size_t end = 0;
    float width = 0.0f;       // with its ellipsis
    bool ellipsis = false;    // it ends with "…", after `end`
};

struct TextLimits {
    float wrap = 0.0f;        // above 0: break lines that are wider
    float width = 0.0f;       // above 0: shorten lines that are wider, with an ellipsis
    float height = 0.0f;      // above 0: drop the lines below it; the last one kept ends with an ellipsis
};

struct TextLines {
    Vector<TextLine> lines;
    Vec2 size = vec2(0.0f, 0.0f);   // the widest line; the slots and the room between them
};

enum class TextAlign : std::uint8_t { start, center, end };

// ---- fonts ----

/* A font in a Fonts; 0: none. A font that was removed is not taken for a later one. */
using FontId = std::uint32_t;

/* Lengths in ems (times the text size). */
struct FontMetrics {
    float ascent = 0.8f;       // above the baseline
    float descent = 0.2f;      // below it, positive
    float cap_height = 0.716f;
    float x_height = 0.519f;
};

/* Draws characters that no font has: a browser's canvas, the system. */
class GlyphSource {
public:
    struct Box {
        float advance = 0.0f;           // pixels
        std::int32_t x = 0, y = 0;      // the bitmap's top-left corner from the origin (y down)
        std::int32_t width = 0, height = 0;   // 0: nothing to draw
    };
    virtual ~GlyphSource() = default;
    /* The character at an em of `em` pixels; false when it cannot be drawn. */
    virtual bool measure(char32_t c, float em, Box &box) = 0;
    /* Its coverage for that box: box.width x box.height bytes, top row first. */
    virtual bool draw(char32_t c, float em, const Box &box, std::uint8_t *coverage) = 0;
};

class Fonts {
public:
    Fonts();
    ~Fonts();
    Fonts(const Fonts &) = delete;
    Fonts &operator=(const Fonts &) = delete;

    /* Adds a face of a font file's bytes, which are copied (`face`: of a collection). 0
       when it is no font that can be read. The file is trusted. */
    FontId add(std::span<const std::uint8_t> file, int face = 0);
    bool remove(FontId font);
    /* The font for a FontRef without a family, or with one nobody named. The first font
       added, until one is set. */
    FontId default_font() const noexcept { return default_; }
    void set_default_font(FontId font) noexcept { default_ = font; }
    /* The fonts asked for a character that the main one lacks, in order. */
    void set_fallbacks(std::span<const FontId> fonts);
    /* Names a font: what a FontRef's `family` finds. 0 takes the name away. */
    void set_family(StyleName family, FontId font);
    /* The font of that name, or 0. */
    FontId family(StyleName name) const noexcept;
    /* Whether it has the character itself, without its fallbacks. */
    bool has(FontId font, char32_t c) const;
    /* FontRef::program is a FontId. */
    FontId find(FontRef ref) const noexcept;
    /* Asked after the fallbacks, and for everything while there is no font; null for none. It must outlive the Fonts. */
    void set_glyph_source(GlyphSource *source);

    FontMetrics metrics(FontId font) const noexcept;
    /* Where a line's baseline is, from the top of its slot: capitals and small letters
       look centred in the slot. */
    float baseline(FontId font, float size) const noexcept;

    // ---- measuring ----
    float width(FontId font, float size, std::string_view text) const;
    /* The boundary between two characters that is nearest to x, on one line of text. */
    std::size_t offset_at(FontId font, float size, std::string_view text, float x) const;
    /* Lines break at line feeds; and to fit `wrap`, at spaces, beside a CJK character
       (closing punctuation and small kana start no line, opening brackets end none), and
       between two characters of a word that is too wide alone. */
    void lay_out(FontId font, float size, std::string_view text, const TextLimits &limits, TextLines &out) const;

    // ---- drawing ----
    /* One line of text, its baseline starting at `at`. Everything is drawn `zoom` times as
       big, for a window of `scale` framebuffer pixels to a logical one: the glyphs are made
       for that size. Returns the x after the text. */
    float draw(DrawList &list, FontId font, float size, std::string_view text, Vec2 at, Color color,
               float zoom = 1.0f, float scale = 1.0f);
    /* Text as lay_out gave its lines, in a box: `x` and `y` say where in it. */
    void draw(DrawList &list, FontId font, float size, std::string_view text, const TextLines &lines, Rect box,
              TextAlign x, TextAlign y, Color color, float zoom = 1.0f, float scale = 1.0f);

    /* Before a frame's first draw: glyphs not drawn for a while may give up their room.
       The pixels of the last TextureRequests are no longer needed. */
    void begin_frame();
    /* After the last: what a renderer has to do to the atlas's textures, added to `out`. */
    void end_frame(Vector<TextureRequest> &out);
    /* Makes every texture again in the next frame: for a new renderer. */
    void forget_textures() noexcept;
    /* The atlas's textures are finlet_texture(first), and on from there. */
    static constexpr std::uint64_t first_texture = std::uint64_t{1} << 32;
    std::size_t pages() const noexcept;

private:
    struct Face;
    struct Page;
    /* A character of a font: whose glyph, and its advance in ems. */
    struct Found {
        FontId font = 0;        // 0: the source's
        std::int32_t glyph = 0;
        float advance = 0.0f;
        bool drawn = false;     // it takes room or draws something
    };
    struct Glyph {
        std::uint32_t page = 0;
        std::uint32_t x = 0, y = 0;          // in the page
        std::int32_t width = 0, height = 0;  // 0: nothing to draw
        std::int32_t left = 0, top = 0;      // from the origin, pixels
    };
    struct GlyphKey {
        FontId font = 0;
        std::uint32_t glyph = 0;
        std::uint32_t em = 0;                // eighths of a pixel, and a quarter pixel's shift
        friend bool operator==(const GlyphKey &, const GlyphKey &) noexcept = default;
    };
    struct GlyphHash {
        std::size_t operator()(const GlyphKey &k) const noexcept;
    };
    template <class K, class V, class H = std::hash<K>>
    using Map = std::unordered_map<K, V, H, std::equal_to<K>, Allocator<std::pair<const K, V>>>;

    Face *face(FontId id) const noexcept;
    Found found(FontId font, char32_t c) const;
    float advance(FontId font, float size, char32_t c) const;
    const Glyph *glyph(const Found &f, char32_t c, float em, int shift);
    bool rasterize(const Found &f, char32_t c, float em, int shift, Glyph &out);
    bool place(std::int32_t w, std::int32_t h, Glyph &out);
    void forget_characters() noexcept;
    TextLine shortened(FontId font, float size, std::string_view text, TextLine line, float width, bool force) const;

    Vector<std::unique_ptr<Face>> faces_;    // by FontId - 1; null when removed
    Vector<FontId> fallbacks_;
    Vector<std::pair<StyleName, FontId>> families_;
    FontId default_ = 0;
    GlyphSource *source_ = nullptr;
    mutable Map<char32_t, Found> characters_;    // the source's, without a font
    Vector<std::unique_ptr<Page>> pages_;
    Map<GlyphKey, Glyph, GlyphHash> glyphs_;
    Vector<std::uint8_t> coverage_;
    std::uint64_t frame_ = 1;
};

}  // namespace finlet

#endif
