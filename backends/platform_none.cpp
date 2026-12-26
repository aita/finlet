// Systems without a windowing library of Finlet's yet.
#include "finlet/window.hpp"

namespace finlet {

std::unique_ptr<WindowSystem> make_window_system() { return nullptr; }
Vector<SystemFont> system_ui_fonts() { return {}; }
GlyphSource *system_glyphs() { return nullptr; }
std::optional<SystemFont> system_styled_font(bool, bool) { return std::nullopt; }
std::optional<SystemFont> system_monospace_font() { return std::nullopt; }

}  // namespace finlet
