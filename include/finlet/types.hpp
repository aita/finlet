/*
 * Finlet UI's small types: vectors, rectangles, edges, colours, and texture and
 * window ids.
 *
 * Two kinds:
 * - The API types Vec2, Rect, Edges and Color, which programs and widgets pass
 *   to Finlet, can be the program's own. A build that defines FINLET_USE_CONFIG
 *   includes <finlet_config.hpp> (from its include path), which may define
 *   FINLET_VEC2, FINLET_RECT, FINLET_EDGES and FINLET_COLOR as types of the
 *   program's (an engine's vocabulary types): Finlet then uses them directly,
 *   with no conversion. Each one not defined is Finlet's own (finlet::basic).
 *   The concepts below say what such a type must have; Finlet reads and writes
 *   only its fields, through the free functions here, never its methods or
 *   operators.
 * - The protocol types a backend reads (basic::Vec2 and basic::Rect inside
 *   Vertex, DrawCmd and Event; TextureId; WindowId) are always Finlet's own, so
 *   one backend works with every configuration.
 *
 * The config header may also define FINLET_ALLOC and FINLET_FREE (memory.hpp).
 *
 * Coordinates are logical pixels, x to the right and y down, with the origin at
 * a window's top-left corner. DrawData::scale maps them to framebuffer pixels.
 */
#ifndef FINLET_TYPES_HPP
#define FINLET_TYPES_HPP

#include <cmath>
#include <concepts>
#include <cstdint>
#include <type_traits>
#include <utility>

#if defined(FINLET_USE_CONFIG)
#include <finlet_config.hpp>
#endif

namespace finlet {

namespace basic {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

/* An axis-aligned rectangle; a NaN or negative size is empty. */
struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

/* Space on each side of a box (margins, padding, borders, nine-slice insets). */
struct Edges {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

/* An sRGB colour with straight (not premultiplied) alpha, 8 bits a channel. */
struct Color {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;
};

}  // namespace basic

template <class T>
using field_t = std::remove_cvref_t<T>;

/* x and y, floating point, and T{x, y} makes one; no w (that is a rectangle). */
template <class T>
concept Vec2Like = std::floating_point<field_t<decltype(std::declval<T &>().x)>> &&
                   std::floating_point<field_t<decltype(std::declval<T &>().y)>> &&
                   requires { T{0.0f, 0.0f}; } && !requires(T &t) { t.w; };

/* x, y, w and h, floating point, and T{x, y, w, h} makes one. */
template <class T>
concept RectLike = std::floating_point<field_t<decltype(std::declval<T &>().x)>> &&
                   std::floating_point<field_t<decltype(std::declval<T &>().y)>> &&
                   std::floating_point<field_t<decltype(std::declval<T &>().w)>> &&
                   std::floating_point<field_t<decltype(std::declval<T &>().h)>> &&
                   requires { T{0.0f, 0.0f, 0.0f, 0.0f}; };

/* left, top, right and bottom, floating point, and T{l, t, r, b} makes one. */
template <class T>
concept EdgesLike = std::floating_point<field_t<decltype(std::declval<T &>().left)>> &&
                    std::floating_point<field_t<decltype(std::declval<T &>().top)>> &&
                    std::floating_point<field_t<decltype(std::declval<T &>().right)>> &&
                    std::floating_point<field_t<decltype(std::declval<T &>().bottom)>> &&
                    requires { T{0.0f, 0.0f, 0.0f, 0.0f}; };

/* r, g, b and a, all of one arithmetic type (8-bit integers: 0..255;
   floating point: 0..1), straight alpha, default-constructible. */
template <class T>
concept ColorLike = std::default_initializable<T> &&
                    std::is_arithmetic_v<field_t<decltype(std::declval<T &>().r)>> &&
                    std::same_as<field_t<decltype(std::declval<T &>().r)>, field_t<decltype(std::declval<T &>().g)>> &&
                    std::same_as<field_t<decltype(std::declval<T &>().r)>, field_t<decltype(std::declval<T &>().b)>> &&
                    std::same_as<field_t<decltype(std::declval<T &>().r)>, field_t<decltype(std::declval<T &>().a)>>;

#if defined(FINLET_VEC2)
using Vec2 = FINLET_VEC2;
#else
using Vec2 = basic::Vec2;
#endif
#if defined(FINLET_RECT)
using Rect = FINLET_RECT;
#else
using Rect = basic::Rect;
#endif
#if defined(FINLET_EDGES)
using Edges = FINLET_EDGES;
#else
using Edges = basic::Edges;
#endif
#if defined(FINLET_COLOR)
using Color = FINLET_COLOR;
#else
using Color = basic::Color;
#endif

static_assert(Vec2Like<Vec2>, "FINLET_VEC2 needs floating-point x and y, and T{x, y}");
static_assert(RectLike<Rect>, "FINLET_RECT needs floating-point x, y, w and h, and T{x, y, w, h}");
static_assert(EdgesLike<Edges>, "FINLET_EDGES needs floating-point left, top, right and bottom, and T{l, t, r, b}");
static_assert(ColorLike<Color>, "FINLET_COLOR needs r, g, b and a of one arithmetic type");

// ---- vectors and rectangles: any of the types above, through their fields ----

template <Vec2Like V = Vec2>
constexpr V vec2(float x, float y) noexcept {
    return V{static_cast<field_t<decltype(V{}.x)>>(x), static_cast<field_t<decltype(V{}.y)>>(y)};
}
template <RectLike R = Rect>
constexpr R rect(float x, float y, float w, float h) noexcept {
    using F = field_t<decltype(R{}.x)>;
    return R{static_cast<F>(x), static_cast<F>(y), static_cast<F>(w), static_cast<F>(h)};
}
template <EdgesLike E = Edges>
constexpr E edges(float left, float top, float right, float bottom) noexcept {
    using F = field_t<decltype(E{}.left)>;
    return E{static_cast<F>(left), static_cast<F>(top), static_cast<F>(right), static_cast<F>(bottom)};
}
/* The same vector or rectangle as another type (the program's and Finlet's own). */
template <Vec2Like To, Vec2Like From>
constexpr To as(From v) noexcept { return vec2<To>(static_cast<float>(v.x), static_cast<float>(v.y)); }
template <RectLike To, RectLike From>
constexpr To as(From r) noexcept {
    return rect<To>(static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h));
}

template <Vec2Like V>
constexpr V add(V a, V b) noexcept { return vec2<V>(float(a.x + b.x), float(a.y + b.y)); }
template <Vec2Like V>
constexpr V sub(V a, V b) noexcept { return vec2<V>(float(a.x - b.x), float(a.y - b.y)); }
template <Vec2Like V>
constexpr V mul(V a, float s) noexcept { return vec2<V>(float(a.x * s), float(a.y * s)); }

template <Vec2Like A, Vec2Like B>
constexpr bool equal(A a, B b) noexcept { return float(a.x) == float(b.x) && float(a.y) == float(b.y); }
template <RectLike A, RectLike B>
constexpr bool equal(A a, B b) noexcept {
    return float(a.x) == float(b.x) && float(a.y) == float(b.y) && float(a.w) == float(b.w) && float(a.h) == float(b.h);
}

template <RectLike R>
constexpr float right(R r) noexcept { return float(r.x + r.w); }
template <RectLike R>
constexpr float bottom(R r) noexcept { return float(r.y + r.h); }
template <RectLike R>
constexpr bool is_empty(R r) noexcept { return !(r.w > 0) || !(r.h > 0); }
/* Half-open: the right and bottom edges are outside. */
template <RectLike R, Vec2Like V>
constexpr bool contains(R r, V p) noexcept {
    return p.x >= r.x && p.y >= r.y && float(p.x) < right(r) && float(p.y) < bottom(r);
}
/* The overlap of two rectangles; empty (w or h 0) when they do not overlap. */
template <RectLike R>
constexpr R intersect(R a, R b) noexcept {
    float l = float(a.x > b.x ? a.x : b.x);
    float t = float(a.y > b.y ? a.y : b.y);
    float r = right(a) < right(b) ? right(a) : right(b);
    float bm = bottom(a) < bottom(b) ? bottom(a) : bottom(b);
    return rect<R>(l, t, r > l ? r - l : 0.0f, bm > t ? bm - t : 0.0f);
}

// ---- colours ----

namespace detail {
template <class F>
constexpr F channel_from_8(std::uint8_t v) noexcept {
    if constexpr (std::is_floating_point_v<F>) return static_cast<F>(v) / F(255);
    else return static_cast<F>(v);
}
template <class F>
constexpr std::uint32_t channel_to_8(F v) noexcept {
    if constexpr (std::is_floating_point_v<F>) {
        if (!(v > 0)) return 0;
        if (v >= 1) return 255;
        return static_cast<std::uint32_t>(v * F(255) + F(0.5));
    } else {
        return v <= 0 ? 0u : v >= 255 ? 255u : static_cast<std::uint32_t>(v);
    }
}
}  // namespace detail

/* A colour from 8-bit channels, in any ColorLike type. */
template <ColorLike C = Color>
constexpr C rgba8(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) noexcept {
    using F = field_t<decltype(C{}.r)>;
    C c{};
    c.r = detail::channel_from_8<F>(r);
    c.g = detail::channel_from_8<F>(g);
    c.b = detail::channel_from_8<F>(b);
    c.a = detail::channel_from_8<F>(a);
    return c;
}
/* 0xRRGGBBAA, as colours are usually written. */
template <ColorLike C = Color>
constexpr C color_hex(std::uint32_t rgba) noexcept {
    return rgba8<C>(static_cast<std::uint8_t>(rgba >> 24), static_cast<std::uint8_t>(rgba >> 16),
                    static_cast<std::uint8_t>(rgba >> 8), static_cast<std::uint8_t>(rgba));
}
/* The same colour as another type. */
template <ColorLike To, ColorLike From>
constexpr To as(From c) noexcept {
    using F = field_t<decltype(c.r)>;
    auto b = [](F v) { return static_cast<std::uint8_t>(detail::channel_to_8<F>(v)); };
    return rgba8<To>(b(c.r), b(c.g), b(c.b), b(c.a));
}
/* The vertex form: premultiplied by alpha (rounded), r in the low byte, then g,
   b, a (bytes R, G, B, A in memory on a little-endian machine). */
template <ColorLike C>
constexpr std::uint32_t vertex_color(C c) noexcept {
    using F = field_t<decltype(c.r)>;
    std::uint32_t a = detail::channel_to_8<F>(c.a);
    auto mul = [a](F ch) { return (detail::channel_to_8<F>(ch) * a + 127) / 255; };
    return mul(c.r) | mul(c.g) << 8 | mul(c.b) << 16 | a << 24;
}

// ---- limits ----

/* The largest length, position or weight a control takes (either sign). */
inline constexpr float max_length = 1.0e9f;

// ---- ids (always Finlet's own) ----

/*
 * A texture, as draw commands name it:
 * - none: no texture; the backend samples opaque white, so the vertex colour shows;
 * - Finlet's own: textures Finlet creates, updates and destroys through
 *   TextureRequests (the font atlas, images it decoded); the backend keeps a
 *   table from their values to its own textures;
 * - the program's: textures the program made itself with its backend (a game's
 *   render target in a viewport control, an image it loaded); the value is
 *   whatever that backend gave it (a handle, a pointer), and Finlet only passes
 *   it through.
 * The owner is a field of its own, so no value of a program's handle (tagged
 * pointers included) can be mistaken for one of Finlet's.
 */
struct TextureId {
    enum class Owner : std::uint8_t { none, finlet, program };

    Owner owner = Owner::none;
    std::uint64_t value = 0;

    static constexpr TextureId finlet_texture(std::uint64_t v) noexcept { return {Owner::finlet, v}; }
    static constexpr TextureId program_texture(std::uint64_t v) noexcept { return {Owner::program, v}; }
    constexpr bool none() const noexcept { return owner == Owner::none; }
    friend constexpr bool operator==(TextureId a, TextureId b) noexcept = default;
};

/* A window, as the platform backend numbers it; 0 is the main (or only) window. */
using WindowId = std::uint32_t;

}  // namespace finlet

#endif
