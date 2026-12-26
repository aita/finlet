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
   1.57 * rad long), with a feather one, at least 2 and at most 64 (from a radius of about 80 on,
   the steps grow). Clamped as a float: rad may be huge. */
int quarter_segments(float rad, float feather) noexcept {
    if (feather > 0.0f) return static_cast<int>(std::clamp(std::ceil(rad * 1.57f / feather), 4.0f, 64.0f));
    return static_cast<int>(std::clamp(std::ceil(rad * 0.785f), 2.0f, 64.0f));
}

/* The outline `by` further out (below 0: further in), with as many points. */
void grown_outline(basic::Rect r, float rad, float by, int n, Vector<Vec2> &points) {
    by = std::max(by, -std::min(r.w, r.h) * 0.5f);
    rounded_outline({r.x - by, r.y - by, r.w + 2.0f * by, r.h + 2.0f * by}, std::max(rad + by, 0.0f), n, points);
}

/* A line's cross section: solid to `solid` from its middle, then fading to `end`. One thinner than
   the feather is fainter instead. */
struct Section {
    float solid, end, strength;
    Section(float width, float feather) noexcept
        : solid(std::max(width - feather, 0.0f) * 0.5f), end(solid + feather), strength(std::min(width / feather, 1.0f)) {}
};

Color weaker(Color c, float strength) noexcept {
    auto b = as<basic::Color>(c);
    b.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(b.a) * strength));
    return as<Color>(b);
}

}  // namespace

void DrawList::bands(std::span<const Vector<Vec2>> rings, std::span<const std::uint32_t> colors) {
    const auto base = static_cast<std::uint32_t>(vertices_.size());
    const auto count = static_cast<std::uint32_t>(rings[0].size());
    for (std::size_t r = 0; r < rings.size(); ++r)
        for (const Vec2 &p : rings[r]) vertices_.push_back({as<V>(p), {}, colors[r]});
    for (std::uint32_t r = 0; r + 1 < rings.size(); ++r)
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint32_t j = (i + 1) % count, a = base + r * count, b = a + count;
            const std::uint32_t idx[6] = {a + i, a + j, b + j, a + i, b + j, b + i};
            indices_.insert(indices_.end(), idx, idx + 6);
        }
    commands_.back().index_count += 6 * count * static_cast<std::uint32_t>(rings.size() - 1);
}

void DrawList::fill_rounded_rect(Rect r_, float radius, Color c) {
    auto r = as<basic::Rect>(r_);
    if (is_empty(r)) return;
    float rad = std::min({radius, r.w * 0.5f, r.h * 0.5f});
    if (!(rad >= 0.5f)) {
        fill_rect(r_, c);
        return;
    }
    const int n = quarter_segments(rad, feather_);
    if (feather_ > 0.0f) {
        if (!begin_shape({})) return;
        Vector<Vec2> rings[2];
        grown_outline(r, rad, feather_ * 0.5f, n, rings[0]);
        grown_outline(r, rad, feather_ * -0.5f, n, rings[1]);
        const std::uint32_t colors[2] = {0, vertex_color(c)};
        bands(rings, colors);
        // The inside, a fan over the inner ring.
        const auto count = static_cast<std::uint32_t>(rings[1].size());
        const auto base = static_cast<std::uint32_t>(vertices_.size()) - count;
        for (std::uint32_t i = 1; i + 1 < count; ++i) {
            const std::uint32_t idx[3] = {base, base + i, base + i + 1};
            indices_.insert(indices_.end(), idx, idx + 3);
        }
        commands_.back().index_count += 3 * (count - 2);
        return;
    }
    Vector<Vec2> points;
    rounded_outline(r, rad, n, points);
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
    int n = quarter_segments(rad, feather_);
    if (feather_ > 0.0f) {
        const Section s(w, feather_);
        Vector<Vec2> rings[4];
        grown_outline(r, rad, s.end - w * 0.5f, n, rings[0]);
        grown_outline(r, rad, s.solid - w * 0.5f, n, rings[1]);
        grown_outline(r, rad, -s.solid - w * 0.5f, n, rings[2]);
        grown_outline(r, rad, -s.end - w * 0.5f, n, rings[3]);
        const std::uint32_t color = vertex_color(weaker(c, s.strength)), colors[4] = {0, color, color, 0};
        bands(rings, colors);
        return;
    }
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
    if (feather_ > 0.0f) {
        // Four points across the line at each of its points: no colour, colour, colour, none.
        const Section s(width, feather_);
        const std::uint32_t color = vertex_color(weaker(c, s.strength)), colors[4] = {0, color, color, 0};
        const float off[4] = {s.end, s.solid, -s.solid, -s.end}, h = width * 0.5f;
        auto base = static_cast<std::uint32_t>(vertices_.size());
        for (std::size_t i = 0; i < n; ++i) {
            bool first = i == 0 && !closed, last = i + 1 == n && !closed;
            V b = last ? normal(i - 1) : normal(i);
            V a = first ? b : normal((i + n - 1) % n);
            V m = add(a, b);
            float dot = m.x * m.x + m.y * m.y;
            m = dot > 0.25f * h * h ? mul(m, 2.0f * h * h / dot) : b;
            for (int k = 0; k < 4; ++k) vertices_.push_back({add(p[i], mul(m, off[k] / h)), {}, colors[k]});
        }
        auto count = static_cast<std::uint32_t>(n), pieces = closed ? count : count - 1;
        for (std::uint32_t i = 0; i < pieces; ++i)
            for (std::uint32_t k = 0; k < 3; ++k) {
                std::uint32_t a = base + 4 * i + k, b = base + 4 * ((i + 1) % count) + k;
                const std::uint32_t idx[6] = {a, b, b + 1, a, b + 1, a + 1};
                indices_.insert(indices_.end(), idx, idx + 6);
            }
        commands_.back().index_count += 18 * pieces;
        if (closed) return;
        for (int end = 0; end < 2; ++end) {
            // Half a circle past the end, from one side of the line to the other.
            const V at = end == 0 ? p[0] : p[n - 1], side = mul(normal(end == 0 ? 0 : n - 2), end == 0 ? 1.0f : -1.0f);
            const float steps = std::clamp(std::ceil(s.end * 2.0f / feather_), 4.0f, 32.0f);
            const auto first = static_cast<std::uint32_t>(vertices_.size());
            vertices_.push_back({at, {}, color});
            for (float i = 0.0f; i <= steps; i += 1.0f) {
                const float t = 3.14159265358979f * i / steps, x = std::cos(t) / h, y = std::sin(t) / h;
                const V d{side.x * x - side.y * y, side.y * x + side.x * y};
                vertices_.push_back({add(at, mul(d, s.solid)), {}, color});
                vertices_.push_back({add(at, mul(d, s.end)), {}, 0});
            }
            const auto many = static_cast<std::uint32_t>(steps);
            for (std::uint32_t i = 0; i < many; ++i) {
                const std::uint32_t a = first + 1 + 2 * i;
                const std::uint32_t idx[9] = {first, a, a + 2, a, a + 1, a + 3, a, a + 3, a + 2};
                indices_.insert(indices_.end(), idx, idx + 9);
            }
            commands_.back().index_count += 9 * many;
        }
        return;
    }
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
    V z{};
    if (feather_ > 0.0f && std::fabs(d.x) > 1e-3f && std::fabs(d.y) > 1e-3f) {   // a slanted one
        const Section s(width, feather_);
        const std::uint32_t color = vertex_color(weaker(c, s.strength)), colors[4] = {0, color, color, 0};
        const float off[4] = {s.end, s.solid, -s.solid, -s.end};
        const auto base = static_cast<std::uint32_t>(vertices_.size());
        for (const V &at : {a, b})
            for (int k = 0; k < 4; ++k)
                vertices_.push_back({add(at, mul(V{-d.y / len, d.x / len}, off[k])), {}, colors[k]});
        for (std::uint32_t k = 0; k < 3; ++k) {
            const std::uint32_t i = base + k, idx[6] = {i, i + 4, i + 5, i, i + 5, i + 1};
            indices_.insert(indices_.end(), idx, idx + 6);
        }
        commands_.back().index_count += 18;
        return;
    }
    V n{-d.y / len * width * 0.5f, d.x / len * width * 0.5f};
    quad(add(a, n), add(b, n), sub(b, n), sub(a, n), z, z, z, z, vertex_color(c));
}

void DrawList::fill_convex(std::span<const Vec2> points, Color c) {
    if (points.size() < 3 || !begin_shape({})) return;
    if (feather_ > 0.0f) {
        Vector<V> p;    // without repeated points
        for (const Vec2 &q : points)
            if (V v = as<V>(q); p.empty() || !equal(p.back(), v)) p.push_back(v);
        while (p.size() > 1 && equal(p.front(), p.back())) p.pop_back();
        const std::size_t n = p.size();
        if (n < 3) return;
        float area = 0.0f;
        for (std::size_t i = 0; i < n; ++i) {
            const V a = sub(p[i], p[0]), b = sub(p[(i + 1) % n], p[0]);
            area += a.x * b.y - a.y * b.x;
        }
        const float way = area < 0.0f ? -1.0f : 1.0f;
        auto normal = [&](std::size_t i) {    // of the edge from point i, outwards
            const V d = sub(p[(i + 1) % n], p[i]);
            const float k = way / std::sqrt(d.x * d.x + d.y * d.y);
            return V{d.y * k, -d.x * k};
        };
        const auto base = static_cast<std::uint32_t>(vertices_.size()), color = vertex_color(c);
        const auto count = static_cast<std::uint32_t>(n);
        for (std::size_t i = 0; i < n; ++i) {
            const V m = add(normal((i + n - 1) % n), normal(i));
            const float dot = m.x * m.x + m.y * m.y;
            const V by = mul(m, feather_ * 0.5f * std::min(2.0f / std::max(dot, 1e-6f), 4.0f));
            vertices_.push_back({sub(p[i], by), {}, color});
            vertices_.push_back({add(p[i], by), {}, 0});
        }
        for (std::uint32_t i = 1; i + 1 < count; ++i) {
            const std::uint32_t idx[3] = {base, base + 2 * i, base + 2 * i + 2};
            indices_.insert(indices_.end(), idx, idx + 3);
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint32_t a = base + 2 * i, b = base + 2 * ((i + 1) % count);
            const std::uint32_t idx[6] = {a, b, b + 1, a, b + 1, a + 1};
            indices_.insert(indices_.end(), idx, idx + 6);
        }
        commands_.back().index_count += 3 * (count - 2) + 6 * count;
        return;
    }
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

void DrawList::shadow(Rect r_, float radius, float blur, Color c) {
    const auto r = as<basic::Rect>(r_);
    if (is_empty(r)) return;
    if (!(blur > feather_)) return fill_rounded_rect(r_, radius, c);
    if (!begin_shape({})) return;
    // As a Gaussian blur makes a straight edge, `blur` being two of its deviations; a small thing's shadow is
    // fainter also in its middle, and corners are at least as round as the blur makes them.
    constexpr std::size_t steps = 12;
    const float half = std::min(r.w, r.h) * 0.5f, by = std::sqrt(2.0f) * blur * 0.5f;
    const float rad = std::min(std::max(radius, blur * 0.5f), half);
    const float peak = std::erf(r.w * 0.5f / by) * std::erf(r.h * 0.5f / by) / (0.5f * std::erfc(-half / by));
    const float out = blur * 1.25f, in = -std::min(blur, half);
    const int n = static_cast<int>(std::clamp(std::ceil((rad + blur) * 0.4f), 4.0f, 16.0f));
    Vector<Vec2> rings[steps];
    std::uint32_t colors[steps];
    for (std::size_t i = 0; i < steps; ++i) {
        const float d = out + (in - out) * static_cast<float>(i) / static_cast<float>(steps - 1);
        grown_outline(r, rad, d, n, rings[i]);
        colors[i] = i == 0 ? 0 : vertex_color(weaker(c, std::min(0.5f * std::erfc(d / by) * peak, 1.0f)));
    }
    bands(rings, colors);
    const auto count = static_cast<std::uint32_t>(rings[steps - 1].size());
    const auto base = static_cast<std::uint32_t>(vertices_.size()) - count;
    for (std::uint32_t i = 1; i + 1 < count; ++i) {
        const std::uint32_t idx[3] = {base, base + i, base + i + 1};
        indices_.insert(indices_.end(), idx, idx + 3);
    }
    commands_.back().index_count += 3 * (count - 2);
}

namespace {

std::uint32_t mix_packed(std::uint32_t a, std::uint32_t b, float k) noexcept {
    std::uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        const auto x = static_cast<float>(a >> shift & 255u), y = static_cast<float>(b >> shift & 255u);
        out |= static_cast<std::uint32_t>(std::lround(x + (y - x) * k)) << shift;
    }
    return out;
}

}  // namespace

void DrawList::shade(Mark since, Vec2 from_, Vec2 to_, std::span<const Color> colors, std::span<const float> at) {
    const std::size_t count = std::min(colors.size(), at.size());
    if (since.index >= indices_.size() || count == 0) return;
    const V from = as<V>(from_), d = sub(as<V>(to_), from);
    const float length = d.x * d.x + d.y * d.y;
    const auto way = [&](V p) { return length > 0.0f ? ((p.x - from.x) * d.x + (p.y - from.y) * d.y) / length : 0.0f; };

    // Triangles that a colour's place goes through are cut there: between two places the colours
    // of the corners make those of the middle.
    Vector<std::uint32_t> before, after(indices_.begin() + static_cast<std::ptrdiff_t>(since.index), indices_.end());
    for (std::size_t k = 0; k < count; ++k) {
        before.swap(after);
        after.clear();
        for (std::size_t i = 0; i + 2 < before.size(); i += 3) {
            const std::uint32_t t[3] = {before[i], before[i + 1], before[i + 2]};
            float w[3];
            bool below = false, above = false;
            for (int j = 0; j < 3; ++j) {
                w[j] = way(vertices_[t[j]].pos) - at[k];
                if (std::fabs(w[j]) < 1.0e-4f) w[j] = 0.0f;
                below = below || w[j] < 0.0f;
                above = above || w[j] > 0.0f;
            }
            if (!below || !above) {
                after.insert(after.end(), t, t + 3);
                continue;
            }
            std::uint32_t part[2][4];
            std::size_t size[2] = {0, 0};
            for (int j = 0; j < 3; ++j) {
                const int next = (j + 1) % 3;
                if (w[j] <= 0.0f) part[0][size[0]++] = t[j];
                if (w[j] >= 0.0f) part[1][size[1]++] = t[j];
                if (w[j] * w[next] < 0.0f) {
                    const Vertex a = vertices_[t[j]], b = vertices_[t[next]];
                    const float f = w[j] / (w[j] - w[next]);
                    part[0][size[0]++] = part[1][size[1]++] = static_cast<std::uint32_t>(vertices_.size());
                    vertices_.push_back({{a.pos.x + (b.pos.x - a.pos.x) * f, a.pos.y + (b.pos.y - a.pos.y) * f},
                                         {a.uv.x + (b.uv.x - a.uv.x) * f, a.uv.y + (b.uv.y - a.uv.y) * f},
                                         mix_packed(a.color, b.color, f)});
                }
            }
            for (int side = 0; side < 2; ++side)
                for (std::size_t j = 1; j + 1 < size[side]; ++j) {
                    const std::uint32_t idx[3] = {part[side][0], part[side][j], part[side][j + 1]};
                    after.insert(after.end(), idx, idx + 3);
                }
        }
    }
    indices_.resize(since.index);
    indices_.insert(indices_.end(), after.begin(), after.end());
    commands_.back().index_count = static_cast<std::uint32_t>(indices_.size()) - commands_.back().index_offset;

    for (std::size_t i = since.vertex; i < vertices_.size(); ++i) {
        Vertex &v = vertices_[i];
        const float t = way(v.pos);
        std::size_t k = 0;
        while (k + 1 < count && t > at[k + 1]) ++k;
        const std::uint32_t a = vertex_color(colors[k]), b = vertex_color(colors[std::min(k + 1, count - 1)]);
        const float room = k + 1 < count ? at[k + 1] - at[k] : 0.0f;
        const float f = room > 0.0f ? std::clamp((t - at[k]) / room, 0.0f, 1.0f) : t > at[k] ? 1.0f : 0.0f;
        v.color = mix_packed(0, mix_packed(a, b, f), static_cast<float>(v.color >> 24) / 255.0f);
    }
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
