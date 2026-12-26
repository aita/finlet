/*
 * Motion: something that takes its time. Ui::animate runs it.
 *
 *     ui.animate(panel.control(), Moving::opacity, 1.0f, {.seconds = 0.2});
 *     ui.animate(card.control(), {.seconds = 0.4, .ease = Ease::spring}, [&](float t) { card.set_turn(t); });
 *
 * The colours of a control go from one state to another by themselves: the style value "transition" says
 * in how many seconds.
 */
#ifndef FINLET_MOTION_HPP
#define FINLET_MOTION_HPP

#include <cstdint>

namespace finlet {

/* How it goes from 0 to 1. The last three go past 1 or back on the way. */
enum class Ease : std::uint8_t {
    linear,
    in,         // slow at first
    out,        // slow at the end
    in_out,     // both
    overshoot,  // past the end, and back to it
    bounce,     // falls on the end, and jumps a few times
    spring,     // about the end, less and less
};

/* `t` from 0 to 1; exactly 0 and 1 there. */
float ease(Ease how, float t) noexcept;

struct Motion {
    double seconds = 0.2;
    Ease ease = Ease::out;
    double delay = 0.0;    // before it begins; until then it stands at 0
    int times = 1;         // 0: until it is stopped
    bool back = false;     // every second time goes backwards
};

/* What of a control may move. The first three change only how it is drawn and hit. */
enum class Moving : std::uint8_t { opacity, scale, shift, position, size, min_size };

}  // namespace finlet

#endif
