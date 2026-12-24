#include "finlet/curve.hpp"

#include <algorithm>
#include <cmath>

namespace finlet {

namespace {

using V = basic::Vec2;

V mix(V a, float ka, V b, float kb) { return {a.x * ka + b.x * kb, a.y * ka + b.y * kb}; }
float distance(V a, V b) { return std::hypot(a.x - b.x, a.y - b.y); }

/* Adds the curve's points after its first. */
void flatten(V a, V b, V c, V d, float tolerance, Vector<Vec2> &out) {
    // The segments of n equal steps are within |B''| / 8n^2 of the curve, and |B''| <= 6 bend.
    float bend = std::max(std::hypot(a.x - 2 * b.x + c.x, a.y - 2 * b.y + c.y),
                          std::hypot(b.x - 2 * c.x + d.x, b.y - 2 * c.y + d.y));
    float steps = std::ceil(std::sqrt(0.75f * bend / std::max(tolerance, 1.0e-3f)));
    int n = steps >= 1.0f ? static_cast<int>(std::min(steps, 256.0f)) : 1;    // (a NaN: 1)
    for (int i = 1; i < n; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(n), u = 1.0f - t;
        V p = mix(a, u * u * u, b, 3 * u * u * t), q = mix(c, 3 * u * t * t, d, t * t * t);
        out.push_back(vec2(p.x + q.x, p.y + q.y));
    }
    out.push_back(as<Vec2>(d));
}

/* The Bezier handle at p, towards q, of a centripetal spline that comes from o. */
V handle(V o, V p, V q) {
    float d1 = std::sqrt(distance(o, p)), d2 = std::sqrt(distance(p, q));
    if (!(d1 > 0.0f) || !(d2 > 0.0f)) return p;
    float k = 1.0f / (3.0f * d1 * (d1 + d2));
    V m = mix(q, d1 * d1 * k, o, -d2 * d2 * k);
    return mix(m, 1.0f, p, (2 * d1 * d1 + 3 * d1 * d2 + d2 * d2) * k);
}

}  // namespace

Vector<Vec2> bezier(Vec2 a, Vec2 b, Vec2 c, Vec2 d, float tolerance) {
    Vector<Vec2> out{a};
    flatten(as<V>(a), as<V>(b), as<V>(c), as<V>(d), tolerance, out);
    return out;
}

Vector<Vec2> smooth_curve(std::span<const Vec2> points, bool closed, float tolerance) {
    Vector<V> p;    // without repeated points
    for (const Vec2 &q : points)
        if (V v = as<V>(q); p.empty() || p.back().x != v.x || p.back().y != v.y) p.push_back(v);
    while (closed && p.size() > 1 && p.front().x == p.back().x && p.front().y == p.back().y) p.pop_back();
    const std::size_t n = p.size();
    Vector<Vec2> out;
    if (n == 0) return out;
    out.push_back(as<Vec2>(p[0]));
    if (n < 3) {
        if (n == 2) out.push_back(as<Vec2>(p[1]));
        return out;
    }
    for (std::size_t i = 0; i < (closed ? n : n - 1); ++i) {
        V from = p[i], to = p[(i + 1) % n];
        V before = i > 0 || closed ? p[(i + n - 1) % n] : from;
        V after = i + 2 < n || closed ? p[(i + 2) % n] : to;
        flatten(from, handle(before, from, to), handle(after, to, from), to, tolerance, out);
    }
    return out;
}

}  // namespace finlet
