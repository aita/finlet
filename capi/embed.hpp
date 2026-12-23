/* For a C++ program (an engine) that has a finlet::Ui of its own and whose scripts use the C API:
   the C functions then work on that Ui. The program goes on giving it events and drawing its
   frames; fin_open and fin_step are not for it. */
#ifndef FINLET_EMBED_HPP
#define FINLET_EMBED_HPP

#include "finlet/ui.hpp"

namespace finlet {

/* Null: no more (before the Ui is destroyed). False when there is one already. */
bool use_for_c(Ui *ui);

}  // namespace finlet

#endif
