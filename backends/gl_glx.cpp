// OpenGL's context on X11. The libraries are loaded when a program runs, and what is used of them
// is declared here, as their binary interface has it: a build needs no headers of X11.
#include <dlfcn.h>

#include <cstdint>
#include <cstring>
#include <string_view>

#include "gl_context.hpp"

namespace finlet::render {

namespace {

struct Display;
struct Visual;
struct Config;
struct Context;
struct ErrorEvent;
using Id = unsigned long;
using ErrorHandler = int (*)(Display *, ErrorEvent *);

struct WindowAttributes {    // XWindowAttributes
    int x, y, width, height, border_width, depth;
    Visual *visual;
    Id root;
    int class_, bit_gravity, win_gravity, backing_store;
    unsigned long backing_planes, backing_pixel;
    int save_under;
    Id colormap;
    int map_installed, map_state;
    long all_event_masks, your_event_mask, do_not_propagate_mask;
    int override_redirect;
    void *screen;
};

#define FINLET_X(X)                                                              \
    X(int, XGetWindowAttributes, (Display *, Id, WindowAttributes *))            \
    X(Id, XVisualIDFromVisual, (Visual *))                                       \
    X(int, XScreenNumberOfScreen, (void *))                                      \
    X(ErrorHandler, XSetErrorHandler, (ErrorHandler))                            \
    X(int, XSync, (Display *, int))                                              \
    X(int, XFree, (void *))
#define FINLET_GLX(X)                                                            \
    X(int, glXQueryExtension, (Display *, int *, int *))                         \
    X(Config **, glXGetFBConfigs, (Display *, int, int *))                       \
    X(int, glXGetFBConfigAttrib, (Display *, Config *, int, int *))              \
    X(void *, glXGetProcAddressARB, (const unsigned char *))                     \
    X(const char *, glXQueryExtensionsString, (Display *, int))                  \
    X(int, glXMakeCurrent, (Display *, Id, Context *))                           \
    X(void, glXDestroyContext, (Display *, Context *))                           \
    X(void, glXSwapBuffers, (Display *, Id))

class Glx final : public GlContext {
public:
    explicit Glx(WindowSystem &system) : system_(system) {}
    ~Glx() override {
        if (!context_) return;
        glXMakeCurrent(display_, 0, nullptr);
        glXDestroyContext(display_, context_);
    }

    bool start() {
        const NativeWindow main = system_.native(0);
        if (main.kind != NativeWindow::Kind::x11 || !main.window || !load()) return false;
        display_ = static_cast<Display *>(main.display);
        const Id window = id(main);
        WindowAttributes about{};
        if (!glXQueryExtension(display_, nullptr, nullptr) || !XGetWindowAttributes(display_, window, &about)) return false;
        const int screen = XScreenNumberOfScreen(about.screen);
        Config *config = config_of(screen, XVisualIDFromVisual(about.visual));
        extensions_ = glXQueryExtensionsString(display_, screen);
        if (!config || !has("GLX_ARB_create_context_profile")) return false;
        using Create = Context *(*)(Display *, Config *, Context *, int, const int *);
        auto create = reinterpret_cast<Create>(find("glXCreateContextAttribsARB"));
        if (!create) return false;
        // (A version that the driver lacks is an error of X, which would end the program.)
        XSync(display_, 0);
        ErrorHandler before = XSetErrorHandler([](Display *, ErrorEvent *) { return 0; });
        if (has("GLX_ARB_create_context_robustness")) context_ = create(display_, config, nullptr, 1, gl_context_with_reset);
        tells_reset_ = context_ != nullptr;
        if (!context_) context_ = create(display_, config, nullptr, 1, gl_context_plain);
        XSync(display_, 0);
        XSetErrorHandler(before);
        if (!context_ || !use(0)) return false;
        if (has("GLX_EXT_swap_control"))
            interval_ext_ = reinterpret_cast<void (*)(Display *, Id, int)>(find("glXSwapIntervalEXT"));
        else if (has("GLX_MESA_swap_control"))
            interval_mesa_ = reinterpret_cast<int (*)(unsigned)>(find("glXSwapIntervalMESA"));
        return true;
    }

    bool use(WindowId window) override {
        const NativeWindow native = system_.native(window);
        if (!native.window) return false;
        window_ = id(native);
        return glXMakeCurrent(display_, window_, context_) != 0;
    }
    void show(bool vsync) override {
        if (interval_ext_) interval_ext_(display_, window_, vsync ? 1 : 0);
        if (interval_mesa_) interval_mesa_(vsync ? 1 : 0);
        glXSwapBuffers(display_, window_);
    }
    void *find(const char *name) override { return glXGetProcAddressARB(reinterpret_cast<const unsigned char *>(name)); }
    bool tells_reset() const noexcept override { return tells_reset_; }

private:
    static Id id(const NativeWindow &w) { return static_cast<Id>(reinterpret_cast<std::uintptr_t>(w.window)); }

    bool load() {
        bool all = true;
        void *library = nullptr;
#define X(result, name, parameters)                                               \
    name = reinterpret_cast<result(*) parameters>(dlsym(library, #name));         \
    all = all && name;
        if (!(library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL))) return false;
        FINLET_X(X)
        if (!(library = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL)) &&
            !(library = dlopen("libGLX.so.0", RTLD_NOW | RTLD_LOCAL)))
            return false;
        FINLET_GLX(X)
#undef X
        return all;
    }
    bool has(const char *name) const {
        for (std::string_view rest = extensions_ ? extensions_ : ""; !rest.empty();) {
            const std::size_t space = rest.find(' ');
            if (rest.substr(0, space) == name) return true;
            rest = space == std::string_view::npos ? std::string_view() : rest.substr(space + 1);
        }
        return false;
    }
    /* The configuration for windows of a visual: two buffers, and no samples of its own. */
    Config *config_of(int screen, Id visual) {
        int count = 0;
        Config **all = glXGetFBConfigs(display_, screen, &count);
        if (!all) return nullptr;
        Config *best = nullptr;
        int least = 0;
        for (int i = 0; i < count; ++i) {
            auto value = [&](int what) {
                int v = 0;
                return glXGetFBConfigAttrib(display_, all[i], what, &v) == 0 ? v : 0;
            };
            const bool draws = (value(0x8010) & 1) && (value(0x8011) & 1);    // on windows, in RGBA
            if (static_cast<Id>(value(0x800B)) != visual || !draws || !value(5)) continue;
            const int cost = value(100001) * 1000 + value(12) + value(13);    // samples, depth, stencil
            if (best && cost >= least) continue;
            best = all[i];
            least = cost;
        }
        XFree(all);
        return best;
    }

    WindowSystem &system_;
    Display *display_ = nullptr;
    Context *context_ = nullptr;
    Id window_ = 0;
    const char *extensions_ = nullptr;
    bool tells_reset_ = false;
    void (*interval_ext_)(Display *, Id, int) = nullptr;
    int (*interval_mesa_)(unsigned) = nullptr;
#define X(result, name, parameters) result(*name) parameters = nullptr;
    FINLET_X(X)
    FINLET_GLX(X)
#undef X
};

}  // namespace

std::unique_ptr<GlContext> make_gl_context(WindowSystem &system) {
    if (system.native(0).kind == NativeWindow::Kind::wayland) return make_egl_context(system);
    auto c = std::make_unique<Glx>(system);
    if (!c->start()) return nullptr;
    return c;
}

}  // namespace finlet::render
