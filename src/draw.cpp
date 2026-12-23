#include "finlet/draw.hpp"

#include <algorithm>
#include <cmath>

namespace finlet {

using V = basic::Vec2;

void DrawList::clear() noexcept {
    vertices_.clear();
    indices_.clear();
    commands_.clear();
    clips_.clear();
}

void DrawList::push_clip(Rect r) { clips_.push_back(intersect(clip(), as<basic::Rect>(r))); }

void DrawList::pop_clip() noexcept {
    if (!clips_.empty()) clips_.pop_back();
}

bool DrawList::begin_shape(TextureId texture) {
    basic::Rect cl = clip();
    if (is_empty(cl)) return false;
    if (!commands_.empty() && equal(commands_.back().clip, cl) && commands_.back().texture == texture)
        return true;
    commands_.push_back({cl, texture, static_cast<std::uint32_t>(indices_.size()), 0});
    return true;
}

void DrawList::quad(V a, V b, V c, V d, V uva, V uvb, V uvc, V uvd, std::uint32_t color) {
    auto base = static_cast<std::uint32_t>(vertices_.size());
    vertices_.push_back({a, uva, color});
    vertices_.push_back({b, uvb, color});
    vertices_.push_back({c, uvc, color});
    vertices_.push_back({d, uvd, color});
    const std::uint32_t idx[6] = {base, base + 1, base + 2, base, base + 2, base + 3};
    indices_.insert(indices_.end(), idx, idx + 6);
    commands_.back().index_count += 6;
}

void DrawList::fill_rect(Rect r_, Color c) {
    auto r = as<basic::Rect>(r_);
    if (is_empty(r) || !begin_shape({})) return;
    V z{};
    quad({r.x, r.y}, {right(r), r.y}, {right(r), bottom(r)}, {r.x, bottom(r)}, z, z, z, z, vertex_color(c));
}

namespace {

/* The outline of a rounded rectangle, clockwise on screen (y down). */
void rounded_outline(basic::Rect r, float rad, int n, Vector<Vec2> &points) {
    constexpr float half_pi = 1.57079632679489661923f;
    const V centres[4] = {{right(r) - rad, r.y + rad}, {right(r) - rad, bottom(r) - rad},
                          {r.x + rad, bottom(r) - rad}, {r.x + rad, r.y + rad}};
    // Top-right corner from -90 degrees to 0, then bottom-right 0..90, bottom-left 90..180,
    // top-left 180..270.
    points.reserve(points.size() + static_cast<std::size_t>(4 * (n + 1)));
    for (int corner = 0; corner < 4; ++corner) {
        float start = (static_cast<float>(corner) - 1.0f) * half_pi;
        for (int i = 0; i <= n; ++i) {
            float t = start + half_pi * static_cast<float>(i) / static_cast<float>(n);
            points.push_back(vec2(centres[corner].x + std::cos(t) * rad, centres[corner].y + std::sin(t) * rad));
        }
    }
}

/* Segments a quarter circle: steps about two pixels long (a quarter circle is about
   1.57 * rad long), at least 2 and at most 64 (from a radius of about 80 on, the steps
   grow). Clamped as a float: rad may be huge. */
int quarter_segments(float rad) noexcept {
    return static_cast<int>(std::clamp(std::ceil(rad * 0.785f), 2.0f, 64.0f));
}

}  // namespace

void DrawList::fill_rounded_rect(Rect r_, float radius, Color c) {
    auto r = as<basic::Rect>(r_);
    if (is_empty(r)) return;
    float rad = std::min({radius, r.w * 0.5f, r.h * 0.5f});
    if (!(rad >= 0.5f)) {
        fill_rect(r_, c);
        return;
    }
    Vector<Vec2> points;
    rounded_outline(r, rad, quarter_segments(rad), points);
    fill_convex(points, c);
}

void DrawList::stroke_rounded_rect(Rect r_, float radius, float width, Color c) {
    auto r = as<basic::Rect>(r_);
    if (is_empty(r) || !(width > 0.0f)) return;
    float rad = std::min({radius, r.w * 0.5f, r.h * 0.5f});
    if (!(rad >= 0.5f)) {
        stroke_rect(r_, width, c);
        return;
    }
    float w = std::min({width, r.w * 0.5f, r.h * 0.5f});
    if (!begin_shape({})) return;
    // As many points inside as outside, each across from its own.
    int n = quarter_segments(rad);
    Vector<Vec2> outer, inner;
    rounded_outline(r, rad, n, outer);
    rounded_outline({r.x + w, r.y + w, r.w - 2.0f * w, r.h - 2.0f * w}, std::max(0.0f, rad - w), n, inner);
    auto base = static_cast<std::uint32_t>(vertices_.size());
    auto count = static_cast<std::uint32_t>(outer.size());
    std::uint32_t color = vertex_color(c);
    for (std::uint32_t i = 0; i < count; ++i) {
        vertices_.push_back({as<V>(outer[i]), {}, color});
        vertices_.push_back({as<V>(inner[i]), {}, color});
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t a = base + 2 * i, b = base + 2 * ((i + 1) % count);
        const std::uint32_t idx[6] = {a, b, b + 1, a, b + 1, a + 1};
        indices_.insert(indices_.end(), idx, idx + 6);
    }
    commands_.back().index_count += 6 * count;
}

void DrawList::polyline(std::span<const Vec2> points, float width, Color c, bool closed) {
    if (!(width > 0.0f)) return;
    Vector<V> p;    // without repeated points
    for (const Vec2 &q : points)
        if (V v = as<V>(q); p.empty() || !equal(p.back(), v)) p.push_back(v);
    while (closed && p.size() > 1 && equal(p.front(), p.back())) p.pop_back();
    const std::size_t n = p.size();
    if (n < 2 || !begin_shape({})) return;
    closed = closed && n > 2;
    auto normal = [&](std::size_t i) {    // of the segment from point i, half the width long
        V d = sub(p[(i + 1) % n], p[i]);
        float k = width * 0.5f / std::sqrt(d.x * d.x + d.y * d.y);
        return V{-d.y * k, d.x * k};
    };
    auto base = static_cast<std::uint32_t>(vertices_.size());
    std::uint32_t color = vertex_color(c);
    for (std::size_t i = 0; i < n; ++i) {
        bool first = i == 0 && !closed, last = i + 1 == n && !closed;
        V b = last ? normal(i - 1) : normal(i);
        V a = first ? b : normal((i + n - 1) % n);
        V m = add(a, b);
        // The corner where the two edges meet, at most 4 half widths away.
        float h = width * 0.5f, dot = m.x * m.x + m.y * m.y;
        m = dot > 0.25f * h * h ? mul(m, 2.0f * h * h / dot) : b;
        vertices_.push_back({add(p[i], m), {}, color});
        vertices_.push_back({sub(p[i], m), {}, color});
    }
    auto count = static_cast<std::uint32_t>(n), pieces = closed ? count : count - 1;
    for (std::uint32_t i = 0; i < pieces; ++i) {
        std::uint32_t a = base + 2 * i, b = base + 2 * ((i + 1) % count);
        const std::uint32_t idx[6] = {a, b, b + 1, a, b + 1, a + 1};
        indices_.insert(indices_.end(), idx, idx + 6);
    }
    commands_.back().index_count += 6 * pieces;
}
void DrawList::stroke_rect(Rect r_, float width, Color c) {
    auto r = as<basic::Rect>(r_);
    if (is_empty(r) || !(width > 0.0f)) return;
    float wx = std::min(width, r.w * 0.5f);
    float wy = std::min(width, r.h * 0.5f);
    fill_rect(rect(r.x, r.y, r.w, wy), c);                              // top
    fill_rect(rect(r.x, bottom(r) - wy, r.w, wy), c);                   // bottom
    fill_rect(rect(r.x, r.y + wy, wx, r.h - 2.0f * wy), c);             // left
    fill_rect(rect(right(r) - wx, r.y + wy, wx, r.h - 2.0f * wy), c);   // right
}

void DrawList::line(Vec2 a_, Vec2 b_, float width, Color c) {
    auto a = as<V>(a_);
    auto b = as<V>(b_);
    V d = sub(b, a);
    float len = std::sqrt(d.x * d.x + d.y * d.y);
    if (!(len > 0.0f) || !(width > 0.0f) || !begin_shape({})) return;
    V n{-d.y / len * width * 0.5f, d.x / len * width * 0.5f};
    V z{};
    quad(add(a, n), add(b, n), sub(b, n), sub(a, n), z, z, z, z, vertex_color(c));
}

void DrawList::fill_convex(std::span<const Vec2> points, Color c) {
    if (points.size() < 3 || !begin_shape({})) return;
    auto base = static_cast<std::uint32_t>(vertices_.size());
    std::uint32_t color = vertex_color(c);
    for (const Vec2 &p : points) vertices_.push_back({as<V>(p), {}, color});
    auto count = static_cast<std::uint32_t>(points.size());
    for (std::uint32_t i = 1; i + 1 < count; ++i) {
        indices_.push_back(base);
        indices_.push_back(base + i);
        indices_.push_back(base + i + 1);
    }
    commands_.back().index_count += 3 * (count - 2);
}

void DrawList::image(Rect r_, TextureId texture, Vec2 uv0_, Vec2 uv1_, Color c) {
    auto r = as<basic::Rect>(r_);
    if (is_empty(r) || !begin_shape(texture)) return;
    auto uv0 = as<V>(uv0_);
    auto uv1 = as<V>(uv1_);
    quad({r.x, r.y}, {right(r), r.y}, {right(r), bottom(r)}, {r.x, bottom(r)},
         uv0, {uv1.x, uv0.y}, uv1, {uv0.x, uv1.y}, vertex_color(c));
}

}  // namespace finlet
