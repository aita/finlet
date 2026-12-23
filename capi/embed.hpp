/* For a C++ program (an engine) that has a finlet::Ui of its own and whose scripts use the C API:
   the C functions then work on that Ui. The program goes on giving it events and drawing its
   frames, and opens and closes its windows; fin_open and fin_step are not for it. Such a program
   links the static library finlet_c_embed:

       use_for_c(&ui);
       ui.set_window(1, size, scale);    // the script is told the number 1
       for (each frame) { frame_for_c(now); draw(ui.frame(now)); }
       ui.forget_window(1);
       window_closed_for_c(1);
       use_for_c(nullptr); */
#ifndef FINLET_EMBED_HPP
#define FINLET_EMBED_HPP

#include "finlet/ui.hpp"

namespace finlet {

/* Null: no more (before the Ui is destroyed). False when there is one already. */
bool use_for_c(Ui *ui);
/* Before the Ui's own frame(): the scripts' timers, and what they do before each frame. */
void frame_for_c(double now);
/* A window is no longer there: the scripts destroy what it showed. */
void window_closed_for_c(WindowId window);

}  // namespace finlet

#endif
