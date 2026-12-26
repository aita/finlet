/*
 * Pictures that a program changes while they are shown: a painting, a map, a camera's image.
 *
 * A Bitmap is pixels in memory: RGBA8 with premultiplied alpha, rows from the top without
 * gaps. It remembers which part changed. Textures shows bitmaps: each has a texture, and a
 * frame sends the parts that changed to the renderer, once however often they changed.
 *
 * A painting program draws its strokes with `stroke` (a brush, from point to point, as thick
 * as the pen presses) and puts its layers together with `blend`.
 */
#ifndef FINLET_BITMAP_HPP
#define FINLET_BITMAP_HPP

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "finlet/draw.hpp"
#include "finlet/memory.hpp"
#include "finlet/types.hpp"

namespace finlet {

/* Whole pixels. */
struct PixelRect {
    std::int32_t x = 0, y = 0, width = 0, height = 0;
    bool empty() const noexcept { return width <= 0 || height <= 0; }
    friend constexpr bool operator==(PixelRect, PixelRect) noexcept = default;
};
PixelRect intersect(PixelRect a, PixelRect b) noexcept;
/* The smallest around both; an empty one adds nothing. */
PixelRect unite(PixelRect a, PixelRect b) noexcept;

enum class BlendMode : std::uint8_t {
    normal,     // over what is there
    erase,      // takes away as much as the source is opaque
    multiply,
    screen,
    add,
    replace,    // instead of what is there, transparent parts included
};

struct Brush {
    Color color = rgba8(0, 0, 0, 255);
    /* From the middle to full transparency of the edge's side: 1 a hard edge (smoothed over
       a pixel), 0 soft from the middle on. */
    float hardness = 1.0f;
    /* The dabs of a stroke: how far apart, in diameters. */
    float spacing = 0.1f;
    /* How much one dab covers, 0..1: below 1 a stroke builds up. */
    float flow = 1.0f;
    BlendMode mode = BlendMode::normal;
};

class Bitmap {
public:
    static constexpr std::uint32_t max_side = 16384;

    Bitmap() = default;
    /* Transparent. A side of 0 or above max_side makes an empty bitmap. */
    Bitmap(std::uint32_t width, std::uint32_t height);

    std::uint32_t width() const noexcept { return width_; }
    std::uint32_t height() const noexcept { return height_; }
    PixelRect bounds() const noexcept { return {0, 0, static_cast<std::int32_t>(width_), static_cast<std::int32_t>(height_)}; }
    std::span<const std::uint8_t> pixels() const noexcept { return pixels_; }
    std::uint32_t row_bytes() const noexcept { return width_ * 4; }
    /* To write to; call `touch` with what changed. */
    std::span<std::uint8_t> edit() noexcept { return pixels_; }
    void touch(PixelRect r) noexcept { changed_ = unite(changed_, intersect(r, bounds())); }

    /* What changed since the last `take_changed`. */
    PixelRect changed() const noexcept { return changed_; }
    PixelRect take_changed() noexcept { return std::exchange(changed_, {}); }

    /* A pixel as a colour with straight alpha; transparent outside. */
    Color pixel(std::int32_t x, std::int32_t y) const noexcept;
    void set_pixel(std::int32_t x, std::int32_t y, Color c) noexcept;
    /* Copies a part out or in: `bytes` rows of straight or premultiplied RGBA8, r.width x 4
       bytes each. False when it does not lie inside, or `bytes` is of another size. */
    bool read(PixelRect r, std::span<std::uint8_t> bytes, bool premultiplied = false) const noexcept;
    bool write(PixelRect r, std::span<const std::uint8_t> bytes, bool premultiplied = false) noexcept;

    void clear(Color c) noexcept;
    void fill(PixelRect r, Color c, BlendMode mode = BlendMode::normal) noexcept;
    /* Colours the area of like colour around a point. `tolerance`: 0 the same colour only, up
       to 255. The part that changed. */
    PixelRect flood_fill(std::int32_t x, std::int32_t y, Color c, std::uint8_t tolerance = 0);
    /* One round dab; places are in pixels, (0.5, 0.5) the middle of the first. */
    PixelRect dab(float x, float y, float diameter, const Brush &brush) noexcept;
    /* Dabs from one point to the next, as thick as given at each. `carry` is how far the last
       dab was, from one piece of a stroke to the next: start a stroke with 0. */
    PixelRect stroke(float x0, float y0, float diameter0, float x1, float y1, float diameter1, const Brush &brush,
                     float &carry) noexcept;
    /* The same along a curve, which leaves the first point towards (cx, cy) and comes to the
       last one from there. */
    PixelRect stroke_curve(float x0, float y0, float diameter0, float cx, float cy, float x1, float y1,
                           float diameter1, const Brush &brush, float &carry);
    /* Puts a part of another bitmap at (x, y). */
    PixelRect blend(const Bitmap &from, PixelRect part, std::int32_t x, std::int32_t y, float opacity = 1.0f,
                    BlendMode mode = BlendMode::normal) noexcept;

    /* A picture file's bytes: PNG, JPEG, BMP or GIF. Empty when it cannot be read, or has more
       pixels than that: a small file may ask for a lot of memory. */
    static constexpr std::uint64_t usual_pixels = std::uint64_t{1} << 26;    // 256 MiB of them
    static Bitmap decode(std::span<const std::uint8_t> file, std::uint64_t max_pixels = usual_pixels);
    /* As a PNG file. */
    Vector<std::uint8_t> encode_png() const;

private:
    std::uint32_t width_ = 0, height_ = 0;
    Vector<std::uint8_t> pixels_;
    PixelRect changed_;
};

/* A file's bytes as text, for a place that takes only text. */
std::string to_base64(std::span<const std::uint8_t> bytes);
/* False for what is no base64. Spaces and line breaks may be in it. */
bool from_base64(std::string_view text, Vector<std::uint8_t> &bytes);

class Textures {
public:
    /* A texture that shows the bitmap, which it keeps. */
    TextureId add(std::shared_ptr<Bitmap> bitmap, TextureFilter filter = TextureFilter::linear);
    bool remove(TextureId id);
    /* Null for a texture that is not here. */
    const std::shared_ptr<Bitmap> &bitmap(TextureId id) const noexcept;
    /* What a renderer has to do, added to `out`. The bitmaps may not change until it did. */
    void collect(Vector<TextureRequest> &out);
    /* Makes every texture again: for a new renderer. */
    void forget_textures() noexcept;

private:
    struct Entry {
        std::uint64_t id = 0;
        std::shared_ptr<Bitmap> bitmap;
        TextureFilter filter = TextureFilter::linear;
        bool made = false;
        std::uint32_t width = 0, height = 0;    // as made
    };
    Vector<Entry> entries_;      // by id
    Vector<std::uint64_t> gone_;
    std::uint64_t last_ = 0;
};

}  // namespace finlet

#endif
