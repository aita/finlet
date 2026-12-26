/* An OpenGL 3.3 context for the windows of a system: WGL on Windows, GLX on X11, EGL
   on Wayland, and WebGL 2, nearly the same, in a browser. */
#ifndef FINLET_RENDERERS_GL_CONTEXT_HPP
#define FINLET_RENDERERS_GL_CONTEXT_HPP

#include <memory>

#include "finlet/window.hpp"

namespace finlet::render {

#if defined(_WIN32)
#define FINLET_GLAPI __stdcall
#else
#define FINLET_GLAPI
#endif

class GlContext {
public:
    virtual ~GlContext() = default;
    /* Makes it current on a window. Every window has the main one's pixel format. */
    virtual bool use(WindowId window) = 0;
    /* Before a window is destroyed. */
    virtual void forget(WindowId window) { (void)window; }
    /* The current window, as drawn. */
    virtual void show(bool vsync) = 0;
    /* A function of OpenGL, or null. */
    virtual void *find(const char *name) = 0;
    /* Whether the context was made to be lost when the graphics card is reset. */
    virtual bool tells_reset() const noexcept = 0;
};

/* Current on the main window; null where there is no OpenGL 3.3. */
std::unique_ptr<GlContext> make_gl_context(WindowSystem &system);
/* The one for Wayland's windows, which that calls. */
std::unique_ptr<GlContext> make_egl_context(WindowSystem &system);

/* What a context is asked for (the same in WGL and GLX): version 3.3, core profile; the first
   also to tell when it is lost. */
inline constexpr int gl_context_with_reset[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0x2094, 0x4, 0x8256, 0x8252, 0};
inline constexpr int gl_context_plain[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};

}  // namespace finlet::render

#endif
