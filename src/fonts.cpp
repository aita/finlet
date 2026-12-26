// Fonts, and the atlas their glyphs are drawn into.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "finlet/text.hpp"
#include "stb_truetype.hpp"

namespace finlet {

namespace {

constexpr std::uint32_t page_side = 1024;
constexpr std::size_t max_pages = 8;        // more only while one frame needs them
constexpr float max_em = 256.0f;            // bigger text is drawn from glyphs of this size
constexpr float plain_advance = 0.55f;      // without a font

bool is_space(char32_t c) noexcept {
    return c == 0x20 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F ||
           c == 0x3000;
}
bool is_control(char32_t c) noexcept { return c < 0x20 || (c >= 0x7F && c < 0xA0); }

}  // namespace

struct Fonts::Face {
    Vector<std::uint8_t> file;
    stbtt_fontinfo info{};
    float em = 0.0f;                 // ems in a font unit
    FontMetrics metrics;
    mutable Map<char32_t, Found> characters;
};

/* A texture of glyphs, in rows. */
struct Fonts::Page {
    struct Row {
        std::uint32_t y = 0;
        std::uint32_t height = 0;
        std::uint32_t x = 0;         // where its free room starts
    };
    Vector<std::uint8_t> pixels = Vector<std::uint8_t>(std::size_t{page_side} * page_side);
    Vector<Row> rows;
    std::uint32_t free_y = 0;
    std::uint64_t used = 0;          // the frame it was last drawn from
    bool made = false;               // the renderer has it
    std::uint32_t x0 = page_side, y0 = page_side, x1 = 0, y1 = 0;   // what changed since
};

std::size_t Fonts::GlyphHash::operator()(const GlyphKey &k) const noexcept {
    std::uint64_t h = (std::uint64_t{k.font} << 32 ^ k.glyph) * 0x9E3779B97F4A7C15u;
    h = (h ^ (h >> 29) ^ k.em) * 0xBF58476D1CE4E5B9u;
    return static_cast<std::size_t>(h ^ (h >> 32));
}

Fonts::Fonts() = default;
Fonts::~Fonts() = default;

Fonts::Face *Fonts::face(FontId id) const noexcept {
    return id == 0 || id > faces_.size() ? nullptr : faces_[id - 1].get();
}

std::size_t Fonts::pages() const noexcept { return pages_.size(); }

FontId Fonts::add(std::span<const std::uint8_t> file, int index) {
    if (file.size() < 12 || index < 0) return 0;
    auto f = std::make_unique<Face>();
    f->file.assign(file.begin(), file.end());
    int offset = stbtt_GetFontOffsetForIndex(f->file.data(), index);
    if (offset < 0 || !stbtt_InitFont(&f->info, f->file.data(), offset)) return 0;
    f->em = stbtt_ScaleForMappingEmToPixels(&f->info, 1.0f);
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&f->info, &ascent, &descent, &gap);
    f->metrics.ascent = static_cast<float>(ascent) * f->em;
    f->metrics.descent = static_cast<float>(-descent) * f->em;
    auto height = [&](char32_t c, float &out) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        int glyph = stbtt_FindGlyphIndex(&f->info, static_cast<int>(c));
        if (glyph != 0 && stbtt_GetGlyphBox(&f->info, glyph, &x0, &y0, &x1, &y1) && y1 > 0)
            out = static_cast<float>(y1) * f->em;
    };
    height(U'H', f->metrics.cap_height);
    height(U'x', f->metrics.x_height);
    faces_.push_back(std::move(f));
    auto id = static_cast<FontId>(faces_.size());
    if (default_ == 0) default_ = id;
    return id;
}

bool Fonts::remove(FontId font) {
    if (!face(font)) return false;
    faces_[font - 1] = nullptr;
    if (default_ == font) default_ = 0;
    std::erase(fallbacks_, font);
    std::erase_if(families_, [font](const auto &f) { return f.second == font; });
    // (Its glyphs stay in their page until that is emptied; no later font has its number.)
    forget_characters();
    return true;
}

void Fonts::forget_characters() noexcept {
    for (auto &f : faces_)
        if (f) f->characters.clear();
    characters_.clear();
}

void Fonts::set_fallbacks(std::span<const FontId> fonts) {
    fallbacks_.clear();
    for (FontId f : fonts)
        if (face(f)) fallbacks_.push_back(f);
    forget_characters();
}

void Fonts::set_family(StyleName family, FontId font) {
    std::erase_if(families_, [family](const auto &f) { return f.first == family; });
    if (!family.none() && face(font)) families_.push_back({family, font});
}

FontId Fonts::family(StyleName name) const noexcept {
    for (const auto &[known, font] : families_)
        if (known == name && !name.none()) return font;
    return 0;
}

bool Fonts::has(FontId font, char32_t c) const {
    return face(font) && found(font, c).font == font;
}

FontId Fonts::find(FontRef ref) const noexcept {
    if (ref.program != 0) {
        if (ref.program <= faces_.size() && face(static_cast<FontId>(ref.program)))
            return static_cast<FontId>(ref.program);
    } else if (!ref.family.none()) {
        for (const auto &[name, font] : families_)
            if (name == ref.family) return font;
    }
    return default_;
}

void Fonts::set_glyph_source(GlyphSource *source) {
    source_ = source;
    forget_characters();
}

FontMetrics Fonts::metrics(FontId font) const noexcept {
    const Face *f = face(font);
    return f ? f->metrics : FontMetrics{};
}

float Fonts::baseline(FontId font, float size) const noexcept {
    // Half way between the middle of the capitals and that of the small letters is the
    // middle of the slot.
    FontMetrics m = metrics(font);
    return size * 0.5f + (m.cap_height + m.x_height) * 0.25f * size;
}

Fonts::Found Fonts::found(FontId font, char32_t c) const {
    const Face *main = face(font);
    const Found nothing{0, 0, plain_advance, false};
    if (!main && !source_) return nothing;
    auto &characters = main ? main->characters : characters_;
    if (auto it = characters.find(c); it != characters.end()) return it->second;

    auto glyph_of = [](FontId id, const Face &f, int glyph) {
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&f.info, glyph, &advance, &bearing);
        return Found{id, glyph, static_cast<float>(advance) * f.em, true};
    };
    Found out;
    bool have = false;
    if (int g = main ? stbtt_FindGlyphIndex(&main->info, static_cast<int>(c)) : 0) {
        out = glyph_of(font, *main, g);
        have = true;
    }
    for (std::size_t i = 0; !have && i < fallbacks_.size(); ++i) {
        const Face *f = face(fallbacks_[i]);
        int g = f && fallbacks_[i] != font ? stbtt_FindGlyphIndex(&f->info, static_cast<int>(c)) : 0;
        if (g == 0) continue;
        Found at = glyph_of(fallbacks_[i], *f, g);
        // (An empty outline of a character that is seen: a colour glyph, which is not drawn.)
        if (stbtt_IsGlyphEmpty(&f->info, g) && !is_space(c) && at.advance > 0.0f) continue;
        out = at;
        have = true;
    }
    if (!have && source_) {
        GlyphSource::Box box;
        if (source_->measure(c, 32.0f, box) && std::isfinite(box.advance) && box.advance >= 0.0f) {
            out = {0, static_cast<std::int32_t>(c), box.advance / 32.0f, true};
            have = true;
        }
    }
    if (!have) out = main ? glyph_of(font, *main, 0) : nothing;   // the font's "missing" box
    characters.emplace(c, out);
    return out;
}

float Fonts::advance(FontId font, float size, char32_t c) const {
    if (c == U'\t') return 4.0f * advance(font, size, U' ');
    if (is_control(c)) return 0.0f;
    float a = found(font, c).advance * size;
    return face(font) || source_ ? std::round(a) : a;
}

// ---- glyphs ----

bool Fonts::place(std::int32_t w_, std::int32_t h_, Glyph &out) {
    // One empty pixel right of and below each, so that no glyph shows at another's edge.
    auto w = static_cast<std::uint32_t>(w_) + 1;
    auto h = static_cast<std::uint32_t>(h_) + 1;
    if (w > page_side || h > page_side) return false;
    auto put = [&](std::uint32_t index) {
        Page &p = *pages_[index];
        Page::Row *best = nullptr;
        for (Page::Row &r : p.rows)
            if (r.height >= h && page_side - r.x >= w && (!best || r.height < best->height)) best = &r;
        // (A row much higher than the glyph is left to bigger ones while there is room.)
        std::uint32_t height = (h + 3) & ~std::uint32_t{3};
        if ((!best || best->height > height + height / 2) && page_side - p.free_y >= height) {
            p.rows.push_back({p.free_y, height, 0});
            p.free_y += height;
            best = &p.rows.back();
        }
        if (!best) return false;
        out.page = index;
        out.x = best->x;
        out.y = best->y;
        best->x += w;
        return true;
    };
    for (std::uint32_t i = 0; i < pages_.size(); ++i)
        if (put(i)) return true;
    // No room: empty the page that was not used for the longest time, or add one.
    if (pages_.size() >= max_pages) {
        auto oldest = std::min_element(pages_.begin(), pages_.end(),
                                       [](const auto &a, const auto &b) { return a->used < b->used; });
        if ((*oldest)->used < frame_) {
            auto index = static_cast<std::uint32_t>(oldest - pages_.begin());
            std::erase_if(glyphs_, [index](const auto &g) { return g.second.width > 0 && g.second.page == index; });
            Page &p = **oldest;
            std::fill(p.pixels.begin(), p.pixels.end(), std::uint8_t{0});
            p.rows.clear();
            p.free_y = 0;
            p.x0 = p.y0 = 0;
            p.x1 = p.y1 = page_side;
            return put(index);
        }
    }
    pages_.push_back(std::make_unique<Page>());
    return put(static_cast<std::uint32_t>(pages_.size() - 1));
}

bool Fonts::rasterize(const Found &f, char32_t c, float em, int shift, Glyph &out) {
    const Face *font = face(f.font);
    GlyphSource::Box box;
    float scale = 0.0f, sub = static_cast<float>(shift) * 0.25f;
    if (font) {
        scale = font->em * em;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBoxSubpixel(&font->info, f.glyph, scale, scale, sub, 0.0f, &x0, &y0, &x1, &y1);
        box = {0.0f, x0, y0, x1 - x0, y1 - y0};
    } else if (!source_ || !source_->measure(c, em, box)) {
        return false;
    }
    if (box.width <= 0 || box.height <= 0 || !place(box.width, box.height, out)) return false;
    coverage_.assign(static_cast<std::size_t>(box.width) * static_cast<std::size_t>(box.height), 0);
    if (font)
        stbtt_MakeGlyphBitmapSubpixel(&font->info, coverage_.data(), box.width, box.height, box.width, scale, scale,
                                      sub, 0.0f, f.glyph);
    else
        source_->draw(c, em, box, coverage_.data());
    out.width = box.width;
    out.height = box.height;
    out.left = box.x;
    out.top = box.y;
    Page &p = *pages_[out.page];
    auto w = static_cast<std::uint32_t>(box.width);
    auto h = static_cast<std::uint32_t>(box.height);
    for (std::uint32_t row = 0; row < h; ++row)
        std::memcpy(p.pixels.data() + std::size_t{out.y + row} * page_side + out.x,
                    coverage_.data() + std::size_t{row} * w, w);
    p.x0 = std::min(p.x0, out.x);
    p.y0 = std::min(p.y0, out.y);
    p.x1 = std::max(p.x1, out.x + w);
    p.y1 = std::max(p.y1, out.y + h);
    return true;
}

const Fonts::Glyph *Fonts::glyph(const Found &f, char32_t c, float em, int shift) {
    GlyphKey key{f.font, static_cast<std::uint32_t>(f.glyph),
                 static_cast<std::uint32_t>(em * 8.0f) << 2 | static_cast<std::uint32_t>(shift)};
    auto it = glyphs_.find(key);
    if (it == glyphs_.end()) {
        Glyph g;
        if (!rasterize(f, c, em, shift, g)) g = {};
        it = glyphs_.emplace(key, g).first;
    }
    if (it->second.width == 0) return nullptr;
    pages_[it->second.page]->used = frame_;
    return &it->second;
}

float Fonts::draw(DrawList &list, FontId font, float size, std::string_view text, Vec2 at_, Color color, float zoom,
                  float scale) {
    auto at = as<basic::Vec2>(at_);
    float device = zoom * scale;    // framebuffer pixels in a pixel of the text's own
    if ((!face(font) && !source_) || !(size > 0.0f) || !(device > 0.0f) || !std::isfinite(size * device) || !std::isfinite(at.x) ||
        !std::isfinite(at.y))
        return at.x + width(font, size, text) * zoom;
    float wanted = size * device;
    // Eighths of a pixel, so that a size that changes smoothly shares glyphs.
    float em = std::max(std::round(std::min(wanted, max_em) * 8.0f) / 8.0f, 0.125f);
    float grow = wanted > max_em ? wanted / em : 1.0f;
    // Whole pixels, for sharp glyphs. (At a fractional scale the ones after the first
    // fall between two, and are made for the nearest quarter.)
    float x = std::round(at.x * scale);
    float y = std::round(at.y * scale);
    basic::Rect clip = list.clip();
    float pen = 0.0f;
    for (std::size_t i = 0; i < text.size();) {
        char32_t c = next_code_point(text, i);
        float a = advance(font, size, c);
        float gx = x + pen * device;
        pen += a;
        if (is_control(c) || is_space(c)) continue;
        // (Far outside the clip: no glyph is wider than a few ems.)
        if (gx / scale > right(clip) + wanted * 2.0f / scale || (gx + wanted * 4.0f) / scale < clip.x) continue;
        float quarter = std::round(gx * 4.0f);
        float whole = std::floor(quarter * 0.25f);
        int shift = grow > 1.0f ? 0 : static_cast<int>(quarter - whole * 4.0f);
        const Glyph *g = glyph(found(font, c), c, em, shift);
        if (!g) continue;
        Rect r = rect((whole + static_cast<float>(g->left) * grow) / scale,
                      (y + static_cast<float>(g->top) * grow) / scale, static_cast<float>(g->width) * grow / scale,
                      static_cast<float>(g->height) * grow / scale);
        constexpr float texel = 1.0f / static_cast<float>(page_side);
        Vec2 uv0 = vec2(static_cast<float>(g->x) * texel, static_cast<float>(g->y) * texel);
        Vec2 uv1 = vec2(static_cast<float>(g->x + static_cast<std::uint32_t>(g->width)) * texel,
                        static_cast<float>(g->y + static_cast<std::uint32_t>(g->height)) * texel);
        list.image(r, TextureId::finlet_texture(first_texture + g->page), uv0, uv1, color);
    }
    return at.x + pen * zoom;
}

void Fonts::begin_frame() { ++frame_; }

void Fonts::end_frame(Vector<TextureRequest> &out) {
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        Page &p = *pages_[i];
        TextureRequest r;
        r.id = TextureId::finlet_texture(first_texture + i);
        r.format = TextureFormat::a8;
        r.row_bytes = page_side;
        if (!p.made) {
            r.width = r.height = page_side;
            r.pixels = p.pixels.data();
            out.push_back(r);
            p.made = true;
        } else if (p.x1 > p.x0 && p.y1 > p.y0) {
            r.kind = TextureRequest::Kind::update;
            r.x = p.x0;
            r.y = p.y0;
            r.width = p.x1 - p.x0;
            r.height = p.y1 - p.y0;
            r.pixels = p.pixels.data() + std::size_t{p.y0} * page_side + p.x0;
            out.push_back(r);
        }
        p.x0 = p.y0 = page_side;
        p.x1 = p.y1 = 0;
    }
}

void Fonts::forget_textures() noexcept {
    for (auto &p : pages_) p->made = false;
}

}  // namespace finlet
