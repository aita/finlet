/*
 * What Finlet hands a renderer backend: triangles (DrawList), the textures they
 * sample (TextureRequest), and one Frame a frame: texture changes for every
 * window first, then one DrawData per window.
 *
 * A renderer backend does, each frame:
 *   1. apply Frame::textures in order (create, update, destroy); they are shared
 *      by every window;
 *   2. for each window's DrawData, each list in DrawData::lists in order, and
 *      each command in it in order: set the scissor to cmd.clip times
 *      DrawData::scale (left and top rounded down, right and bottom rounded up,
 *      then clamped to the framebuffer: an unclipped command carries
 *      DrawList::no_clip), bind cmd.texture (opaque white for none), and draw
 *      cmd.index_count indices from cmd.index_offset of the list's index
 *      buffer, over its vertex buffer;
 *   3. blend premultiplied alpha (ONE, ONE_MINUS_SRC_ALPHA, for colour and
 *      alpha alike), in sRGB-encoded space (a framebuffer or texture view that
 *      does not convert to linear), without depth test or face culling.
 * Positions are logical pixels; the projection maps (0, 0)..DrawData::size to
 * the window's framebuffer. Everything here a backend reads is Finlet's own
 * (basic::Vec2, basic::Rect), whatever types the build gave the API.
 */
#ifndef FINLET_DRAW_HPP
#define FINLET_DRAW_HPP

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "finlet/memory.hpp"
#include "finlet/types.hpp"

namespace finlet {

struct Vertex {
    basic::Vec2 pos;
    basic::Vec2 uv;                // 0..1 across the texture; ignored for TextureId none
    std::uint32_t color = 0;  // vertex_color(): premultiplied RGBA8
};
// The layout backends describe to their graphics APIs.
static_assert(sizeof(Vertex) == 20);
static_assert(offsetof(Vertex, pos) == 0 && offsetof(Vertex, uv) == 8 && offsetof(Vertex, color) == 16);

struct DrawCmd {
    basic::Rect clip;        // logical pixels; never empty (empty clips draw nothing and make no command)
    TextureId texture;
    std::uint32_t index_offset = 0;
    std::uint32_t index_count = 0;
};

/*
 * Triangles in submission order, cut into commands where the clip rectangle or
 * the texture changes. Each shape call appends its vertices and indices and
 * extends the last command, or starts a new one. With a feather, round and
 * slanted edges fade out over that width; without one they are hard, and a
 * backend that wants them smooth renders with MSAA.
 */
class DrawList {
public:
    /* The clip of shapes outside any push_clip: larger than any window, and
       small enough that times any display scale it stays in a 32-bit integer. */
    static constexpr basic::Rect no_clip{-1.0e6f, -1.0e6f, 2.0e6f, 2.0e6f};

    /* How wide, in logical pixels, an edge fades: one pixel of the screen looks best (1 over
       the scale). 0: not at all. An edge that lies between two pixels stays sharp. `clear`
       keeps it. */
    void set_feather(float width) noexcept { feather_ = width > 0.0f ? width : 0.0f; }
    float feather() const noexcept { return feather_; }

    std::span<const Vertex> vertices() const noexcept { return vertices_; }
    std::span<const std::uint32_t> indices() const noexcept { return indices_; }
    std::span<const DrawCmd> commands() const noexcept { return commands_; }

    /* Empties the list (keeping its memory) and the clip stack. */
    void clear() noexcept;

    /* Clips what follows to r, intersected with the current clip. A NaN or
       negative size clips everything away. */
    void push_clip(Rect r);
    /* Back to the clip before the matching push_clip. Unbalanced pops are ignored. */
    void pop_clip() noexcept;
    basic::Rect clip() const noexcept { return clips_.empty() ? no_clip : clips_.back(); }

    void fill_rect(Rect r, Color c);
    /* A rectangle with rounded corners; radius is clamped to half the shorter side. */
    void fill_rounded_rect(Rect r, float radius, Color c);
    /* The outline of r, `width` thick, inside r. */
    void stroke_rect(Rect r, float width, Color c);
    /* The same along rounded corners. */
    void stroke_rounded_rect(Rect r, float radius, float width, Color c);
    /* Segments from point to point, `width` thick, without overlaps at the corners (a sharp
       one is cut short); closed: back to the first point. The ends are butt, and with a feather
       round. */
    void polyline(std::span<const Vec2> points, float width, Color c, bool closed = false);
    /* A segment `width` thick, with butt ends. */
    void line(Vec2 a, Vec2 b, float width, Color c);
    /* A convex polygon, its points in order (either winding). Fewer than 3 points draw nothing. */
    void fill_convex(std::span<const Vec2> points, Color c);
    /* A textured rectangle: uv0 at r's top-left corner, uv1 at its bottom-right,
       multiplied by c (white: the texture as it is). */
    void image(Rect r, TextureId texture, Vec2 uv0 = vec2(0.0f, 0.0f), Vec2 uv1 = vec2(1.0f, 1.0f),
               Color c = rgba8(255, 255, 255, 255));

    /* What a rectangle with rounded corners keeps from the light: `blur` pixels wide at its edges, half
       of them outside. Under it, too. */
    void shadow(Rect r, float radius, float blur, Color c);

    /* Where the list ends, for `shade`. */
    struct Mark {
        std::size_t vertex = 0, index = 0;
    };
    Mark mark() const noexcept { return {vertices_.size(), indices_.size()}; }
    /* Gives the shape drawn since `since`, in white, the colours of a line from one point to another: each
       of `colors` is at its place `at` (0 to 1, going up), and across the line nothing changes. */
    void shade(Mark since, Vec2 from, Vec2 to, std::span<const Color> colors, std::span<const float> at);

private:
    /* Makes the last command match the current clip and `texture`; returns false
       when the clip is empty (the shape is then skipped). */
    bool begin_shape(TextureId texture);
    void quad(basic::Vec2 a, basic::Vec2 b, basic::Vec2 c, basic::Vec2 d, basic::Vec2 uva,
              basic::Vec2 uvb, basic::Vec2 uvc, basic::Vec2 uvd, std::uint32_t color);

    /* Rings of points, one inside the other, each with its colour: the bands between them. */
    void bands(std::span<const Vector<Vec2>> rings, std::span<const std::uint32_t> colors);

    Vector<Vertex> vertices_;
    Vector<std::uint32_t> indices_;
    Vector<DrawCmd> commands_;
    Vector<basic::Rect> clips_;
    float feather_ = 0.0f;
};

enum class TextureFormat : std::uint8_t {
    rgba8,   // 4 bytes a pixel, sRGB, premultiplied alpha
    a8,      // 1 byte a pixel, sampled as (a, a, a, a): white with that coverage, premultiplied
};

enum class TextureFilter : std::uint8_t {
    linear,
    nearest,   // big square pixels when it is drawn larger: pixel art, a picture zoomed in to edit
};

/*
 * A change to one of Finlet's own textures (TextureId::Owner::finlet). The
 * pixels belong to Finlet and stay valid until the next Frame is built; a
 * backend that needs them later copies them. A program's own textures are
 * expected premultiplied too.
 */
struct TextureRequest {
    enum class Kind : std::uint8_t {
        create,   // make a texture of width x height in `format`; pixels fill all of it (or are null: contents undefined)
        update,   // replace the region x, y, width x height with pixels
        destroy,  // free it; the id is not used again until a later create
    };

    Kind kind = Kind::create;
    TextureId id;
    TextureFormat format = TextureFormat::rgba8;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    const std::uint8_t *pixels = nullptr;
    std::uint32_t row_bytes = 0;   // bytes from one row of pixels to the next
    TextureFilter filter = TextureFilter::linear;   // create
};

/* One window's part of a frame. */
struct DrawData {
    WindowId window = 0;
    basic::Vec2 size;            // the window's size in logical pixels
    float scale = 1.0f;          // framebuffer pixels per logical pixel (2 on a typical high-DPI screen)
    Vector<const DrawList *> lists;   // back to front
};

/* Everything a renderer draws in one frame. */
struct Frame {
    Vector<TextureRequest> textures;   // applied before any window is drawn
    Vector<DrawData> windows;
};

}  // namespace finlet

#endif
