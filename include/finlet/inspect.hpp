/*
 * Looking into a running UI: which control is at a point, and where each of its style values comes
 * from. For an inspector, a test or a log; nothing in Finlet needs it.
 */
#ifndef FINLET_INSPECT_HPP
#define FINLET_INSPECT_HPP

#include <cstdint>
#include <limits>
#include <string>

#include "finlet/router.hpp"

namespace finlet {

/* The innermost visible control at a point of a window, also one that pointers go through (a label).
   Only of roots with a z below `below`: an inspector is above the others and leaves itself out. */
Control *control_at(const Router &router, WindowId window, Vec2 p,
                    std::int32_t below = std::numeric_limits<std::int32_t>::max());

/* A control as a selector would have it, with its states: "Button.primary:hover"; "*" without a type. */
std::string selector_of(const Control &control);

/* Its style values as text, a line each, in the order of `Control::explain_style`:
   "background<tab>#2b6cb0<tab>Button:hover $accent". The last is where it comes from: "own", or the
   selector of the theme's rule and the variable it names; for an inherited one, "from Panel: " and
   where that has it from. */
std::string style_text(const Control &control);

}  // namespace finlet

#endif
