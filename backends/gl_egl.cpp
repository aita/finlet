// OpenGL's context on Wayland, by EGL. The libraries are loaded when a program runs, and what is
// used of them is declared here, as their binary interface has it: a build needs no headers of EGL.
#include <dlfcn.h>

#include <cstdint>
#include <iterator>
#include <string_view>
#include <unordered_map>

#include "gl_context.hpp"
#include "wayland.hpp"

namespace finlet::render {

namespace {

using Display = void *;
using Config = void *;
using Context = void *;
using Surface = void *;
struct NativeSurface;    // wl_egl_window

#define FINLET_EGL(X)                                                            \
    X(Display, eglGetDisplay, (void *))                                          \
    X(unsigned, eglInitialize, (Display, std::int32_t *, std::int32_t *))        \
    X(unsigned, eglTerminate, (Display))                                         \
    X(const char *, eglQueryString, (Display, std::int32_t))                     \
    X(unsigned, eglBindAPI, (unsigned))                                          \
    X(unsigned, eglChooseConfig, (Display, const std::int32_t *, Config *, std::int32_t, std::int32_t *)) \
    X(unsigned, eglGetConfigAttrib, (Display, Config, std::int32_t, std::int32_t *)) \
    X(Context, eglCreateContext, (Display, Config, Context, const std::int32_t *)) \
    X(unsigned, eglDestroyContext, (Display, Context))                           \
    X(Surface, eglCreateWindowSurface, (Display, Config, NativeSurface *, const std::int32_t *)) \
    X(unsigned, eglDestroySurface, (Display, Surface))                           \
    X(unsigned, eglMakeCurrent, (Display, Surface, Surface, Context))            \
    X(unsigned, eglSwapInterval, (Display, std::int32_t))                        \
    X(unsigned, eglSwapBuffers, (Display, Surface))                              \
    X(void *, eglGetProcAddress, (const char *))
#define FINLET_WAYLAND_EGL(X)                                                    \
    X(NativeSurface *, wl_egl_window_create, (void *, int, int))                 \
    X(void, wl_egl_window_destroy, (NativeSurface *))                            \
    X(void, wl_egl_window_resize, (NativeSurface *, int, int, int, int))

class Egl final : public GlContext {
public:
    explicit Egl(WindowSystem &system) : system_(system) {}
    ~Egl() override {
        if (!display_) return;
        eglMakeCurrent(display_, nullptr, nullptr, nullptr);
        while (!windows_.empty()) destroy(windows_.begin()->first);
        if (context_) eglDestroyContext(display_, context_);
        eglTerminate(display_);
    }

    bool start() {
        const NativeWindow main = system_.native(0);
        if (!main.window || !load() || !pace_.start(main.display)) return false;
        // (By its platform where EGL can be told that, or it has to guess what the pointer is.)
        using GetDisplay = Display (*)(unsigned, void *, const void *);
        auto get = reinterpret_cast<GetDisplay>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
        const char *can = eglQueryString(nullptr, 0x3055);
        const bool known = get && can && std::string_view(can).find("EGL_EXT_platform_base") != std::string_view::npos;
        display_ = known ? get(0x31D8, main.display, nullptr) : eglGetDisplay(main.display);
        std::int32_t major = 0, minor = 0;
        if (!display_) return false;
        if (!eglInitialize(display_, &major, &minor)) {
            display_ = nullptr;
            return false;
        }
        if (!eglBindAPI(0x30A2) || !choose()) return false;    // OpenGL, not ES
        const char *extensions = eglQueryString(display_, 0x3055);
        const std::string_view all = extensions ? extensions : "";
        const bool newer = major > 1 || minor >= 5;
        if (!newer && all.find("EGL_KHR_create_context") == std::string_view::npos) return false;
        // Version 3.3, core profile; first also to tell when it is lost.
        constexpr std::int32_t plain[] = {0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038};
        constexpr std::int32_t with_reset[] = {0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x31B2, 1, 0x31BD, 0x31BF, 0x3038};
        if (newer) context_ = eglCreateContext(display_, config_, nullptr, with_reset);
        tells_reset_ = context_ != nullptr;
        if (!context_) context_ = eglCreateContext(display_, config_, nullptr, plain);
        return context_ && use(0);
    }

    bool use(WindowId window) override {
        const NativeWindow native = system_.native(window);
        const WindowSystem::Pixels size = system_.framebuffer_size(window);
        if (!native.window) return false;
        const int width = static_cast<int>(size.width ? size.width : 1), height = static_cast<int>(size.height ? size.height : 1);
        auto it = windows_.find(window);
        if (it == windows_.end()) {
            Window w;
            w.wayland = native.window;
            w.native = wl_egl_window_create(native.window, width, height);
            if (!w.native) return false;
            w.surface = eglCreateWindowSurface(display_, config_, w.native, nullptr);
            w.width = width;
            w.height = height;
            it = windows_.emplace(window, w).first;
            if (!w.surface) {
                destroy(window);
                return false;
            }
        }
        Window &w = it->second;
        if (size.width != 0 && (w.width != width || w.height != height)) {
            wl_egl_window_resize(w.native, width, height, 0, 0);
            w.width = width;
            w.height = height;
        }
        current_ = window;
        return eglMakeCurrent(display_, w.surface, w.surface, context_) != 0;
    }
    void forget(WindowId window) override {
        if (window == 0) return;
        if (current_ == window) use(0);
        destroy(window);
    }
    void show(bool vsync) override {
        auto it = windows_.find(current_);
        const WindowSystem::Pixels size = system_.framebuffer_size(current_);
        if (it == windows_.end() || size.width == 0) return;
        // (EGL's own waiting would last as long as the window is hidden.)
        eglSwapInterval(display_, 0);
        if (vsync) pace_.frame(it->second.wayland);
        eglSwapBuffers(display_, it->second.surface);
    }
    void *find(const char *name) override {
        if (void *f = eglGetProcAddress(name)) return f;
        return gl_ ? dlsym(gl_, name) : nullptr;
    }
    bool tells_reset() const noexcept override { return tells_reset_; }

private:
    struct Window {
        void *wayland = nullptr;
        NativeSurface *native = nullptr;
        Surface surface = nullptr;
        int width = 0, height = 0;
    };

    bool load() {
        bool all = true;
        void *library = nullptr;
        auto open = [](const char *name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); };
#define X(result, name, parameters)                                               \
    name = reinterpret_cast<result(*) parameters>(dlsym(library, #name));         \
    all = all && name;
        if (!(library = open("libEGL.so.1"))) return false;
        FINLET_EGL(X)
        if (!(library = open("libwayland-egl.so.1"))) return false;
        FINLET_WAYLAND_EGL(X)
#undef X
        for (const char *name : {"libOpenGL.so.0", "libGL.so.1"})
            if (!gl_) gl_ = open(name);
        return all;
    }
    /* Windows of 8 bits a colour and no alpha, or they would be seen through. */
    bool choose() {
        constexpr std::int32_t wanted[] = {0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3033, 4, 0x3040, 8, 0x3038};
        Config all[128];
        std::int32_t count = 0;
        if (!eglChooseConfig(display_, wanted, all, static_cast<std::int32_t>(std::size(all)), &count)) return false;
        int least = 0;
        for (std::int32_t i = 0; i < count; ++i) {
            auto value = [&](std::int32_t what) {
                std::int32_t v = 0;
                return eglGetConfigAttrib(display_, all[i], what, &v) ? v : 0;
            };
            // Red, green and blue; alpha; samples; depth and stencil.
            const int deep = value(0x3024) + value(0x3023) + value(0x3022) - 24;
            const int cost = deep * 1000 + value(0x3021) * 1000 + value(0x3031) * 1000 + value(0x3025) + value(0x3026);
            if (config_ && cost >= least) continue;
            config_ = all[i];
            least = cost;
        }
        return config_ != nullptr;
    }
    void destroy(WindowId window) {
        auto it = windows_.find(window);
        if (it == windows_.end()) return;
        pace_.forget(it->second.wayland);
        if (it->second.surface) eglDestroySurface(display_, it->second.surface);
        wl_egl_window_destroy(it->second.native);
        windows_.erase(it);
    }

    WindowSystem &system_;
    wayland::Pace pace_;
    Display display_ = nullptr;
    Config config_ = nullptr;
    Context context_ = nullptr;
    void *gl_ = nullptr;
    WindowId current_ = 0;
    bool tells_reset_ = false;
    std::unordered_map<WindowId, Window> windows_;
#define X(result, name, parameters) result(*name) parameters = nullptr;
    FINLET_EGL(X)
    FINLET_WAYLAND_EGL(X)
#undef X
};

}  // namespace

std::unique_ptr<GlContext> make_egl_context(WindowSystem &system) {
    auto c = std::make_unique<Egl>(system);
    if (!c->start()) return nullptr;
    return c;
}

}  // namespace finlet::render
