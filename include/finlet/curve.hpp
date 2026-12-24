/*
 * Curves as points: what `polyline` draws and a brush follows.
 *
 * `tolerance` is how far the points' segments may be from the curve, in the points' units. A
 * curve that is not a number or has no length gives its end points.
 */
#ifndef FINLET_CURVE_HPP
#define FINLET_CURVE_HPP

#include <span>

#include "finlet/memory.hpp"
#include "finlet/types.hpp"

namespace finlet {

/* The cubic Bezier curve from a to d, which leaves a towards b and comes to d from c. */
Vector<Vec2> bezier(Vec2 a, Vec2 b, Vec2 c, Vec2 d, float tolerance = 0.2f);
/* A smooth curve through all the points (a centripetal Catmull-Rom spline, which makes no loops
   or cusps of its own); closed: back to the first. */
Vector<Vec2> smooth_curve(std::span<const Vec2> points, bool closed = false, float tolerance = 0.2f);

}  // namespace finlet

#endif
