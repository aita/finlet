/*
 * What moves a LayoutKind::scroll control: the wheel, a drag on it or on a control
 * inside, its position bars, and keys.
 *
 * One ScrollDelegate may serve every scroll of a tree. A widget that draws or styles
 * its scroll derives from it, and calls ScrollDelegate::event and destroyed from its
 * own. The style values bar_width and bar_gap say how wide a bar is and how much room is
 * beside it (Control::gutter).
 *
 * - The wheel moves the contents ScrollStyle::step a line: down, or sideways for its
 *   delta.x, with Shift, or when only that axis scrolls. A scroll with nothing hidden
 *   along that axis leaves the wheel to the ones around it.
 * - A drag that starts on the scroll itself moves the contents with the pointer from
 *   the first pixel. One that starts on a control inside does so once it is a
 *   drag_start: a finger's is taken from any control, the mouse's and a pen's from
 *   one that does not handle the drag_start itself (a slider does).
 * - Of scrolls inside scrolls, the innermost that can still move the drag's way takes
 *   it, along the drag's main axis; when all are at their edge, the outermost. That is
 *   decided once, as the drag starts.
 * - Dragging a bar's thumb moves the thumb with the pointer; a press beside it, on the
 *   track, moves a page that way.
 * - PageUp and PageDown (a page), Home and End, when the focus is on it or inside it and
 *   the focused control does not use them: up and down, or sideways when only that
 *   scrolls.
 */
#ifndef FINLET_SCROLL_HPP
#define FINLET_SCROLL_HPP

#include <cstdint>
#include <optional>

#include "finlet/control.hpp"
#include "finlet/memory.hpp"
#include "finlet/router.hpp"
#include "finlet/types.hpp"

namespace finlet {

struct ScrollStyle {
    float step = 40.0f;       // how far a line of the wheel moves the contents
    float bar_width = 8.0f;   // 0: no bars to press
};

/* A position bar, in the scroll's own space: against its right (or bottom) edge, the
   track as long as the view. */
struct ScrollBar {
    Rect track = rect(0.0f, 0.0f, 0.0f, 0.0f);
    Rect thumb = rect(0.0f, 0.0f, 0.0f, 0.0f);
};

class ScrollDelegate : public ControlDelegate {
public:
    /* By default: the bars as wide as the style value bar_width, when something gives it. */
    virtual ScrollStyle style(Control &scroll);

    /* An axis is Direction::column for up and down, Direction::row for sideways. */

    /* The bar along the axis; none when nothing is hidden along it. */
    std::optional<ScrollBar> bar(Control &scroll, Direction axis);
    /* The axis of the bar whose track is at a point of the scroll's space. */
    std::optional<Direction> bar_at(Control &scroll, Vec2 p);
    /* The axis of the bar whose thumb a pointer drags. */
    std::optional<Direction> dragged_bar(const Control &scroll) const noexcept;
    /* How far a page moves: the view, less a small overlap (the step, at most a quarter
       of the view). */
    float page(Control &scroll, Direction axis);
    /* Moves the contents along the axis. Whether they moved. */
    static bool move_by(Control &scroll, Direction axis, float by);

    bool event(Control &scroll, const ControlEvent &event) override;
    void destroyed(Control &scroll) override;
    /* The bars: the background and radius of the parts "track" and "bar", when the styles
       declare them (declare_widget_styles). */
    void draw_over(Control &scroll, Painter &painter) override;

private:
    enum class Mode : std::uint8_t {
        view,    // the contents follow the pointer
        thumb,   // the thumb does
        track,   // a press beside the thumb: moves nothing more
    };
    /* A pointer's left button that a scroll holds. */
    struct Grab {
        ControlId scroll;
        std::uint64_t pointer = 0;
        Mode mode = Mode::view;
        Direction axis = Direction::column;
        basic::Vec2 offset;       // the scroll offset it started from
    };

    Grab *find(ControlId scroll, std::uint64_t pointer) noexcept;
    void drop(ControlId scroll, std::uint64_t pointer);
    void grab(Control &scroll, std::uint64_t pointer, Mode mode, Direction axis = Direction::column);
    static Control *owner(Control &target, Vec2 by) noexcept;

    bool wheel(Control &scroll, const ControlEvent &e);
    bool key(Control &scroll, const ControlEvent &e);
    bool press(Control &scroll, const ControlEvent &e);
    bool drag_start(Control &scroll, const ControlEvent &e);
    bool drag(Control &scroll, const ControlEvent &e);

    Vector<Grab> grabs_;
};

}  // namespace finlet

#endif
