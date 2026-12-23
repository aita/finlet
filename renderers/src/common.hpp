/* What the renderers share. */
#ifndef FINLET_RENDERERS_COMMON_HPP
#define FINLET_RENDERERS_COMMON_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_map>

#include "finlet/draw.hpp"
#include "finlet/renderers.hpp"

namespace finlet::render {

template <class K, class V>
using Map = std::unordered_map<K, V, std::hash<K>, std::equal_to<K>, Allocator<std::pair<const K, V>>>;

struct Scissor {
    std::int32_t x = 0, y = 0, width = 0, height = 0;   // framebuffer pixels, y down
    bool empty() const noexcept { return width <= 0 || height <= 0; }
};

/* A command's clip in the framebuffer: outwards to whole pixels, then inside it. */
inline Scissor scissor(const basic::Rect &clip, float scale, std::uint32_t width, std::uint32_t height) noexcept {
    float l = std::max(std::floor(clip.x * scale), 0.0f);
    float t = std::max(std::floor(clip.y * scale), 0.0f);
    float r = std::min(std::ceil((clip.x + clip.w) * scale), static_cast<float>(width));
    float b = std::min(std::ceil((clip.y + clip.h) * scale), static_cast<float>(height));
    if (!(r > l) || !(b > t)) return {};
    return {static_cast<std::int32_t>(l), static_cast<std::int32_t>(t), static_cast<std::int32_t>(r - l),
            static_cast<std::int32_t>(b - t)};
}

/* From logical pixels to clip space: x * scale.x - 1, and the same down. The size drawn for
   may be a moment behind the framebuffer's: a logical pixel stays `scale` of its pixels. */
inline basic::Vec2 projection(const DrawData &d, std::uint32_t width, std::uint32_t height) noexcept {
    float scale = d.scale > 0.0f ? d.scale : 1.0f;
    return {2.0f * scale / static_cast<float>(width), 2.0f * scale / static_cast<float>(height)};
}

/* The part of a request that lies inside its texture. */
inline bool fits(const TextureRequest &r, std::uint32_t width, std::uint32_t height) noexcept {
    return r.width > 0 && r.height > 0 && r.x <= width && r.y <= height && r.width <= width - r.x &&
           r.height <= height - r.y;
}
inline std::uint32_t pixel_bytes(TextureFormat f) noexcept { return f == TextureFormat::rgba8 ? 4 : 1; }

/* Null when that API does not work here. */
std::unique_ptr<WindowRenderer> make_opengl(WindowSystem &system, const RendererOptions &options);
std::unique_ptr<WindowRenderer> make_direct3d11(WindowSystem &system, const RendererOptions &options);
std::unique_ptr<WindowRenderer> make_vulkan(WindowSystem &system, const RendererOptions &options);

}  // namespace finlet::render

#endif
