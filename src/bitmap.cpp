#include "finlet/bitmap.hpp"
#include "finlet/curve.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "stb_image.hpp"

namespace finlet {

namespace {

using C8 = basic::Color;

constexpr std::uint32_t div255(std::uint32_t v) noexcept { return v / 255; }
std::uint8_t mul8(std::uint32_t a, std::uint32_t b) noexcept { return static_cast<std::uint8_t>(div255(a * b + 127)); }

struct Pixel {
    std::uint8_t r = 0, g = 0, b = 0, a = 0;    // premultiplied
};
Pixel premultiplied(C8 c) noexcept { return {mul8(c.r, c.a), mul8(c.g, c.a), mul8(c.b, c.a), c.a}; }
std::uint8_t straight(std::uint8_t v, std::uint8_t a) noexcept {
    return a == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(std::min(255, (v * 255 + a / 2) / a));
}

/* `s` on the pixel at `d`, s at `cover` (0..255) of its strength. */
void put(std::uint8_t *d, Pixel s, std::uint32_t cover, BlendMode mode) noexcept {
    if (mode == BlendMode::replace) {
        const std::uint8_t from[4] = {s.r, s.g, s.b, s.a};
        for (int i = 0; i < 4; ++i)
            d[i] = static_cast<std::uint8_t>(div255(from[i] * cover + d[i] * (255 - cover) + 127));
        return;
    }
    if (cover != 255) s = {mul8(s.r, cover), mul8(s.g, cover), mul8(s.b, cover), mul8(s.a, cover)};
    if (s.a == 0 && mode != BlendMode::add) return;
    const std::uint32_t rest = 255u - s.a;
    const std::uint8_t from[3] = {s.r, s.g, s.b};
    switch (mode) {
    case BlendMode::erase:
        for (int i = 0; i < 4; ++i) d[i] = mul8(d[i], rest);
        return;
    case BlendMode::normal:
        for (int i = 0; i < 3; ++i) d[i] = static_cast<std::uint8_t>(std::min(255u, from[i] + std::uint32_t{mul8(d[i], rest)}));
        break;
    case BlendMode::multiply:
        for (int i = 0; i < 3; ++i)
            d[i] = static_cast<std::uint8_t>(
                std::min(255u, div255(from[i] * std::uint32_t{d[i]} + from[i] * (255u - d[3]) + 127) + mul8(d[i], rest)));
        break;
    case BlendMode::screen:
        for (int i = 0; i < 3; ++i) d[i] = static_cast<std::uint8_t>(from[i] + d[i] - mul8(from[i], d[i]));
        break;
    default:    // add
        for (int i = 0; i < 3; ++i) d[i] = static_cast<std::uint8_t>(std::min(255, from[i] + d[i]));
        break;
    }
    d[3] = static_cast<std::uint8_t>(std::min(255u, s.a + std::uint32_t{mul8(d[3], rest)}));
    if (mode == BlendMode::add)
        for (int i = 0; i < 3; ++i) d[i] = std::min(d[i], d[3]);
}

std::uint32_t to255(float v) noexcept { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

}  // namespace

PixelRect intersect(PixelRect a, PixelRect b) noexcept {
    std::int64_t l = std::max(a.x, b.x), t = std::max(a.y, b.y);
    std::int64_t r = std::min(std::int64_t{a.x} + a.width, std::int64_t{b.x} + b.width);
    std::int64_t e = std::min(std::int64_t{a.y} + a.height, std::int64_t{b.y} + b.height);
    if (r <= l || e <= t) return {};
    return {static_cast<std::int32_t>(l), static_cast<std::int32_t>(t), static_cast<std::int32_t>(r - l),
            static_cast<std::int32_t>(e - t)};
}
PixelRect unite(PixelRect a, PixelRect b) noexcept {
    if (a.empty()) return b.empty() ? PixelRect{} : b;
    if (b.empty()) return a;
    std::int32_t l = std::min(a.x, b.x), t = std::min(a.y, b.y);
    return {l, t, std::max(a.x + a.width, b.x + b.width) - l, std::max(a.y + a.height, b.y + b.height) - t};
}

Bitmap::Bitmap(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0 || width > max_side || height > max_side) return;
    width_ = width;
    height_ = height;
    pixels_.resize(std::size_t{width} * height * 4);
    changed_ = bounds();
}

Color Bitmap::pixel(std::int32_t x, std::int32_t y) const noexcept {
    if (intersect({x, y, 1, 1}, bounds()).empty()) return rgba8(0, 0, 0, 0);
    const std::uint8_t *p = &pixels_[(std::size_t{width_} * static_cast<std::size_t>(y) + static_cast<std::size_t>(x)) * 4];
    return rgba8(straight(p[0], p[3]), straight(p[1], p[3]), straight(p[2], p[3]), p[3]);
}
void Bitmap::set_pixel(std::int32_t x, std::int32_t y, Color c) noexcept { fill({x, y, 1, 1}, c, BlendMode::replace); }

bool Bitmap::read(PixelRect r, std::span<std::uint8_t> bytes, bool premultiplied) const noexcept {
    if (r.empty() || intersect(r, bounds()) != r) return false;
    auto w = static_cast<std::size_t>(r.width), h = static_cast<std::size_t>(r.height);
    if (bytes.size() != w * h * 4) return false;
    for (std::size_t y = 0; y < h; ++y) {
        const std::uint8_t *from = &pixels_[((y + static_cast<std::size_t>(r.y)) * width_ + static_cast<std::size_t>(r.x)) * 4];
        std::uint8_t *to = &bytes[y * w * 4];
        if (premultiplied) {
            std::memcpy(to, from, w * 4);
            continue;
        }
        for (std::size_t x = 0; x < w; ++x, from += 4, to += 4) {
            for (int i = 0; i < 3; ++i) to[i] = straight(from[i], from[3]);
            to[3] = from[3];
        }
    }
    return true;
}
bool Bitmap::write(PixelRect r, std::span<const std::uint8_t> bytes, bool premultiplied) noexcept {
    if (r.empty() || intersect(r, bounds()) != r) return false;
    auto w = static_cast<std::size_t>(r.width), h = static_cast<std::size_t>(r.height);
    if (bytes.size() != w * h * 4) return false;
    for (std::size_t y = 0; y < h; ++y) {
        const std::uint8_t *from = &bytes[y * w * 4];
        std::uint8_t *to = &pixels_[((y + static_cast<std::size_t>(r.y)) * width_ + static_cast<std::size_t>(r.x)) * 4];
        if (premultiplied) {
            std::memcpy(to, from, w * 4);
            continue;
        }
        for (std::size_t x = 0; x < w; ++x, from += 4, to += 4) {
            for (int i = 0; i < 3; ++i) to[i] = mul8(from[i], from[3]);
            to[3] = from[3];
        }
    }
    touch(r);
    return true;
}

void Bitmap::clear(Color c) noexcept { fill(bounds(), c, BlendMode::replace); }

void Bitmap::fill(PixelRect r, Color c, BlendMode mode) noexcept {
    r = intersect(r, bounds());
    const Pixel s = premultiplied(as<C8>(c));
    for (std::int32_t y = r.y; y < r.y + r.height; ++y) {
        std::uint8_t *d = &pixels_[(std::size_t{width_} * static_cast<std::size_t>(y) + static_cast<std::size_t>(r.x)) * 4];
        for (std::int32_t x = 0; x < r.width; ++x, d += 4) put(d, s, 255, mode);
    }
    touch(r);
}

PixelRect Bitmap::flood_fill(std::int32_t x, std::int32_t y, Color c, std::uint8_t tolerance) {
    if (intersect({x, y, 1, 1}, bounds()).empty()) return {};
    const std::size_t w = width_;
    std::uint8_t from[4];
    std::memcpy(from, &pixels_[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 4], 4);
    const Pixel s = premultiplied(as<C8>(c));
    Vector<std::uint8_t> done(w * height_);
    auto like = [&](std::size_t at) {
        if (done[at]) return false;
        for (std::size_t i = 0; i < 4; ++i)
            if (std::abs(pixels_[at * 4 + i] - from[i]) > tolerance) return false;
        return true;
    };
    PixelRect changed;
    Vector<std::pair<std::int32_t, std::int32_t>> seeds{{x, y}};
    const auto wide = static_cast<std::int32_t>(width_), high = static_cast<std::int32_t>(height_);
    while (!seeds.empty()) {
        auto [sx, sy] = seeds.back();
        seeds.pop_back();
        const std::size_t row = static_cast<std::size_t>(sy) * w;
        if (!like(row + static_cast<std::size_t>(sx))) continue;
        std::int32_t l = sx, r = sx;
        while (l > 0 && like(row + static_cast<std::size_t>(l) - 1)) --l;
        while (r + 1 < wide && like(row + static_cast<std::size_t>(r) + 1)) ++r;
        for (std::int32_t i = l; i <= r; ++i) {
            done[row + static_cast<std::size_t>(i)] = 1;
            put(&pixels_[(row + static_cast<std::size_t>(i)) * 4], s, 255, BlendMode::normal);
        }
        changed = unite(changed, {l, sy, r - l + 1, 1});
        for (std::int32_t ny : {sy - 1, sy + 1}) {
            if (ny < 0 || ny >= high) continue;
            bool in = false;    // one seed for each run above and below
            for (std::int32_t i = l; i <= r; ++i) {
                bool now = like(static_cast<std::size_t>(ny) * w + static_cast<std::size_t>(i));
                if (now && !in) seeds.push_back({i, ny});
                in = now;
            }
        }
    }
    touch(changed);
    return changed;
}

PixelRect Bitmap::dab(float cx, float cy, float diameter, const Brush &brush) noexcept {
    if (!(diameter > 0.0f) || !(std::fabs(cx) < 1.0e6f) || !(std::fabs(cy) < 1.0e6f) || diameter > 1.0e5f) return {};
    // A dab thinner than a pixel is a pixel wide, and fainter.
    float faint = std::min(1.0f, diameter);
    float radius = std::max(diameter, 1.0f) * 0.5f;
    float outer = radius + 0.5f;
    auto l = static_cast<std::int32_t>(std::floor(cx - outer)), t = static_cast<std::int32_t>(std::floor(cy - outer));
    PixelRect r = intersect({l, t, static_cast<std::int32_t>(std::ceil(cx + outer)) - l,
                             static_cast<std::int32_t>(std::ceil(cy + outer)) - t},
                            bounds());
    if (r.empty()) return {};
    const Pixel s = premultiplied(as<C8>(brush.color));
    const float core = radius * std::clamp(brush.hardness, 0.0f, 1.0f);
    const float strength = std::clamp(brush.flow, 0.0f, 1.0f) * faint;
    for (std::int32_t y = r.y; y < r.y + r.height; ++y) {
        std::uint8_t *d = &pixels_[(std::size_t{width_} * static_cast<std::size_t>(y) + static_cast<std::size_t>(r.x)) * 4];
        float dy = static_cast<float>(y) + 0.5f - cy;
        for (std::int32_t x = r.x; x < r.x + r.width; ++x, d += 4) {
            float dx = static_cast<float>(x) + 0.5f - cx;
            float far = std::sqrt(dx * dx + dy * dy);
            if (far >= outer) continue;
            float edge = std::min(1.0f, outer - far);                 // smooth over a pixel
            if (far > core && radius > core) {
                float k = std::clamp((far - core) / (radius - core), 0.0f, 1.0f);
                edge = std::min(edge, 1.0f - k * k * (3.0f - 2.0f * k));
            }
            if (std::uint32_t cover = to255(edge * strength)) put(d, s, cover, brush.mode);
        }
    }
    touch(r);
    return r;
}

PixelRect Bitmap::stroke(float x0, float y0, float d0, float x1, float y1, float d1, const Brush &brush,
                         float &carry) noexcept {
    PixelRect changed;
    float dx = x1 - x0, dy = y1 - y0, length = std::sqrt(dx * dx + dy * dy);
    if (!(length < 1.0e6f)) return changed;
    if (!(carry > 0.0f)) {    // the stroke's first dab
        changed = dab(x0, y0, d0, brush);
        carry = 0.0f;
    }
    // `carry`: the way since the last dab. The steps follow the thickness.
    float at = -carry;
    float spacing = std::clamp(brush.spacing, 0.01f, 10.0f);
    for (;;) {
        float k = length > 0.0f ? std::clamp(at / length, 0.0f, 1.0f) : 0.0f;
        float next = at + std::max(0.5f, (d0 + (d1 - d0) * k) * spacing);
        if (next > length) break;
        at = next;
        k = length > 0.0f ? at / length : 0.0f;
        changed = unite(changed, dab(x0 + dx * k, y0 + dy * k, d0 + (d1 - d0) * k, brush));
    }
    carry = std::max(length - at, 1.0e-4f);
    return changed;
}

PixelRect Bitmap::stroke_curve(float x0, float y0, float d0, float cx, float cy, float x1, float y1, float d1,
                               const Brush &brush, float &carry) {
    auto third = [](float end, float middle) { return end + (middle - end) * (2.0f / 3.0f); };
    const Vector<Vec2> points = bezier(vec2(x0, y0), vec2(third(x0, cx), third(y0, cy)),
                                       vec2(third(x1, cx), third(y1, cy)), vec2(x1, y1), 0.1f);
    PixelRect changed;
    const auto pieces = static_cast<float>(points.size() - 1);
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const auto a = as<basic::Vec2>(points[i]), b = as<basic::Vec2>(points[i + 1]);
        const float from = static_cast<float>(i) / pieces, to = static_cast<float>(i + 1) / pieces;
        changed = unite(changed, stroke(a.x, a.y, d0 + (d1 - d0) * from, b.x, b.y, d0 + (d1 - d0) * to, brush, carry));
    }
    return changed;
}

PixelRect Bitmap::blend(const Bitmap &from, PixelRect part, std::int32_t x, std::int32_t y, float opacity,
                        BlendMode mode) noexcept {
    const PixelRect asked = part;
    part = intersect(part, from.bounds());
    x += part.x - asked.x;
    y += part.y - asked.y;
    PixelRect r = intersect({x, y, part.width, part.height}, bounds());
    if (part.empty() || r.empty() || &from == this) return {};
    const std::uint32_t cover = to255(opacity);
    for (std::int32_t row = 0; row < r.height; ++row) {
        const std::uint8_t *s = &from.pixels_[(std::size_t{from.width_} * static_cast<std::size_t>(part.y + r.y - y + row) +
                                               static_cast<std::size_t>(part.x + r.x - x)) * 4];
        std::uint8_t *d = &pixels_[(std::size_t{width_} * static_cast<std::size_t>(r.y + row) + static_cast<std::size_t>(r.x)) * 4];
        if (mode == BlendMode::replace && cover == 255) {
            std::memcpy(d, s, static_cast<std::size_t>(r.width) * 4);
            continue;
        }
        for (std::int32_t i = 0; i < r.width; ++i, s += 4, d += 4) put(d, {s[0], s[1], s[2], s[3]}, cover, mode);
    }
    touch(r);
    return r;
}

Bitmap Bitmap::decode(std::span<const std::uint8_t> file, std::uint64_t max_pixels) {
    int w = 0, h = 0, channels = 0;
    if (file.empty() || file.size() > 0x7FFFFFFF) return {};
    if (!stbi_info_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &channels) || w <= 0 || h <= 0 ||
        w > static_cast<int>(max_side) || h > static_cast<int>(max_side) ||
        static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h) > max_pixels)
        return {};
    stbi_uc *pixels = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &channels, 4);
    if (!pixels) return {};
    Bitmap b(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
    b.write(b.bounds(), {pixels, b.pixels_.size()});
    stbi_image_free(pixels);
    return b;
}

Vector<std::uint8_t> Bitmap::encode_png() const {
    Vector<std::uint8_t> out;
    if (pixels_.empty()) return out;
    Vector<std::uint8_t> all(pixels_.size());
    read(bounds(), all);
    stbi_write_png_to_func(
        [](void *to, void *data, int size) {
            auto *p = static_cast<const std::uint8_t *>(data);
            auto *v = static_cast<Vector<std::uint8_t> *>(to);
            v->insert(v->end(), p, p + size);
        },
        &out, static_cast<int>(width_), static_cast<int>(height_), 4, all.data(), static_cast<int>(row_bytes()));
    return out;
}

// ---- Textures ----

TextureId Textures::add(std::shared_ptr<Bitmap> bitmap, TextureFilter filter) {
    if (!bitmap || bitmap->pixels().empty()) return {};
    entries_.push_back({++last_, std::move(bitmap), filter});
    return TextureId::finlet_texture(last_);
}
bool Textures::remove(TextureId id) {
    auto it = std::find_if(entries_.begin(), entries_.end(),
                           [id](const Entry &e) { return TextureId::finlet_texture(e.id) == id; });
    if (it == entries_.end()) return false;
    if (it->made) gone_.push_back(it->id);
    entries_.erase(it);
    return true;
}
const std::shared_ptr<Bitmap> &Textures::bitmap(TextureId id) const noexcept {
    static const std::shared_ptr<Bitmap> none;
    for (const Entry &e : entries_)
        if (TextureId::finlet_texture(e.id) == id) return e.bitmap;
    return none;
}
void Textures::collect(Vector<TextureRequest> &out) {
    for (std::uint64_t id : gone_) {
        TextureRequest r;
        r.kind = TextureRequest::Kind::destroy;
        r.id = TextureId::finlet_texture(id);
        out.push_back(r);
    }
    gone_.clear();
    // (Two textures may show one bitmap: its change is taken after both.)
    for (Entry &e : entries_) {
        Bitmap &b = *e.bitmap;
        bool make = !e.made || e.width != b.width() || e.height != b.height();
        PixelRect part = make ? b.bounds() : b.changed();
        if (part.empty()) continue;
        TextureRequest r;
        r.kind = make ? TextureRequest::Kind::create : TextureRequest::Kind::update;
        r.id = TextureId::finlet_texture(e.id);
        r.filter = e.filter;
        r.x = static_cast<std::uint32_t>(part.x);
        r.y = static_cast<std::uint32_t>(part.y);
        r.width = static_cast<std::uint32_t>(part.width);
        r.height = static_cast<std::uint32_t>(part.height);
        r.row_bytes = b.row_bytes();
        r.pixels = b.pixels().data() + std::size_t{r.y} * r.row_bytes + std::size_t{r.x} * 4;
        out.push_back(r);
        e.made = true;
        e.width = b.width();
        e.height = b.height();
    }
    for (Entry &e : entries_) e.bitmap->take_changed();
}
void Textures::forget_textures() noexcept {
    gone_.clear();
    for (Entry &e : entries_) e.made = false;
}

// ---- base64 ----

namespace {
constexpr std::string_view base64_digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}

std::string to_base64(std::span<const std::uint8_t> bytes) {
    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::size_t n = std::min<std::size_t>(bytes.size() - i, 3);
        std::uint32_t bits = 0;
        for (std::size_t k = 0; k < 3; ++k) bits = bits << 8 | (k < n ? bytes[i + k] : 0u);
        for (std::size_t k = 0; k < 4; ++k) text += k <= n ? base64_digits[bits >> (18 - 6 * k) & 63] : '=';
    }
    return text;
}
bool from_base64(std::string_view text, Vector<std::uint8_t> &bytes) {
    std::uint32_t bits = 0;
    int have = 0, digits = 0, ends = 0;
    for (char c : text) {
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        const std::size_t v = base64_digits.find(c);
        if (c == '=') {
            ++ends;
        } else if (v == std::string_view::npos || ends != 0) {
            return false;
        } else {
            bits = bits << 6 | static_cast<std::uint32_t>(v);
            have += 6;
            digits = digits % 4 + 1;
            if (have >= 8) {
                have -= 8;
                bytes.push_back(static_cast<std::uint8_t>(bits >> have & 255u));
            }
        }
    }
    return digits % 4 != 1 && ends <= 2 && (ends == 0 || (digits + ends) % 4 == 0);
}

}  // namespace finlet
