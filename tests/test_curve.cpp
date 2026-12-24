#include <cmath>
#include <limits>

#include "check.hpp"
#include "finlet/bitmap.hpp"
#include "finlet/curve.hpp"

using namespace finlet;

namespace {

float gap(Vec2 a, Vec2 b) {
    return std::hypot(static_cast<float>(a.x) - static_cast<float>(b.x), static_cast<float>(a.y) - static_cast<float>(b.y));
}
float nearest(std::span<const Vec2> points, Vec2 to) {
    float best = 1e9f;
    for (const Vec2 &p : points) best = std::fmin(best, gap(p, to));
    return best;
}

}  // namespace

TEST(bezier_follows_the_curve) {
    // A quarter circle of radius 100, as close as a Bezier curve comes to one.
    const float k = 55.2285f;
    auto p = bezier(vec2(100, 0), vec2(100, k), vec2(k, 100), vec2(0, 100), 0.1f);
    CHECK(p.size() > 8 && p.size() < 40);
    CHECK(gap(p.front(), vec2(100, 0)) == 0.0f && gap(p.back(), vec2(0, 100)) == 0.0f);
    for (std::size_t i = 0; i + 1 < p.size(); ++i) {
        CHECK_NEAR(std::hypot(p[i].x, p[i].y), 100, 0.05);
        CHECK_NEAR(std::hypot((p[i].x + p[i + 1].x) / 2, (p[i].y + p[i + 1].y) / 2), 100, 0.15);
    }
    CHECK(bezier(vec2(0, 0), vec2(1, 1), vec2(2, 2), vec2(3, 3)).size() == 2);    // straight
    const float bad = std::numeric_limits<float>::quiet_NaN();
    CHECK(bezier(vec2(0, 0), vec2(bad, 1), vec2(2, 2), vec2(3, 3)).size() == 2);
    CHECK(bezier(vec2(0, 0), vec2(1e30f, 1), vec2(2, 2), vec2(3, 3)).size() == 257);
}

TEST(smooth_curve_goes_through_its_points) {
    const Vec2 at[] = {vec2(0, 0), vec2(50, 40), vec2(50, 40), vec2(60, 40), vec2(200, 0)};
    auto p = smooth_curve(at);
    CHECK(p.size() > 8);
    for (const Vec2 &a : at) CHECK(nearest(p, a) == 0.0f);
    for (std::size_t i = 0; i + 1 < p.size(); ++i) CHECK(p[i + 1].x > p[i].x);    // no loop
    const Vec2 square[] = {vec2(0, 0), vec2(10, 0), vec2(10, 10), vec2(0, 10), vec2(0, 0)};
    auto round = smooth_curve(square, true, 0.01f);
    CHECK(gap(round.front(), round.back()) == 0.0f);
    CHECK(nearest(round, vec2(-1.25f, 5)) < 0.8f);    // it bulges on the last side too
    CHECK(smooth_curve({}).empty() && smooth_curve(std::span(at, 1)).size() == 1);
    CHECK(smooth_curve(std::span(at, 2)).size() == 2);
}

TEST(bitmap_stroke_along_a_curve) {
    Bitmap one(100, 100), straight(100, 100);
    Brush brush{rgba8(0, 0, 0)};
    float carry = 0;
    PixelRect r = one.stroke_curve(10, 10, 4, 90, 10, 90, 90, 4, brush, carry);
    CHECK(r.x == 7 || r.x == 8);
    CHECK(carry > 0.0f);
    auto alpha = [&one](int x, int y) { return as<basic::Color>(one.pixel(x, y)).a; };
    CHECK(alpha(70, 30) == 255 && alpha(50, 50) == 0);    // (its middle is at 70, 30)
    CHECK(alpha(89, 10) == 0 && alpha(89, 88) == 255);
    // Along a straight line it is a stroke.
    carry = 0;
    straight.stroke_curve(10, 20, 6, 50, 20, 90, 20, 6, brush, carry);
    Bitmap line(100, 100);
    float other = 0;
    line.stroke(10, 20, 6, 90, 20, 6, brush, other);
    CHECK(std::equal(line.pixels().begin(), line.pixels().end(), straight.pixels().begin()) && carry == other);
    const float bad = std::numeric_limits<float>::quiet_NaN();
    CHECK(one.stroke_curve(bad, 0, 4, 0, 0, 5, 5, 4, brush, carry).empty());
}
