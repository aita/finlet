// OpenGL's context on Windows.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>

#include "gl_context.hpp"

namespace finlet::render {

namespace {

class Wgl final : public GlContext {
public:
    explicit Wgl(WindowSystem &system) : system_(system) {}
    ~Wgl() override {
        wglMakeCurrent(nullptr, nullptr);
        if (context_) wglDeleteContext(context_);
        if (library_) FreeLibrary(library_);
    }

    bool start() {
        library_ = LoadLibraryExW(L"opengl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library_ || !use(0)) return false;
        // A plain context first: only from it can a core one be asked for.
        HGLRC plain = wglCreateContext(dc_);
        if (!plain || !wglMakeCurrent(dc_, plain)) {
            if (plain) wglDeleteContext(plain);
            return false;
        }
        using Create = HGLRC(WINAPI *)(HDC, HGLRC, const int *);
        auto create = reinterpret_cast<Create>(reinterpret_cast<void *>(wglGetProcAddress("wglCreateContextAttribsARB")));
        if (create) {
            context_ = create(dc_, nullptr, gl_context_with_reset);
            tells_reset_ = context_ != nullptr;
            if (!context_) context_ = create(dc_, nullptr, gl_context_plain);
        }
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(plain);
        if (!context_ || !wglMakeCurrent(dc_, context_)) return false;
        swap_interval_ = reinterpret_cast<BOOL(WINAPI *)(int)>(find("wglSwapIntervalEXT"));
        return true;
    }

    bool use(WindowId window) override {
        auto hwnd = static_cast<HWND>(system_.native(window).window);
        if (!hwnd) return false;
        dc_ = GetDC(hwnd);    // (the window's own: it is not given back)
        if (GetPixelFormat(dc_) == 0) {
            PIXELFORMATDESCRIPTOR p{};
            p.nSize = sizeof p;
            p.nVersion = 1;
            p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
            p.iPixelType = PFD_TYPE_RGBA;
            p.cColorBits = 24;
            p.cAlphaBits = 8;
            if (format_ == 0) format_ = ChoosePixelFormat(dc_, &p);
            if (format_ == 0 || !SetPixelFormat(dc_, format_, &p)) return false;
        }
        return !context_ || wglMakeCurrent(dc_, context_);
    }
    void show(bool vsync) override {
        if (swap_interval_) swap_interval_(vsync ? 1 : 0);
        SwapBuffers(dc_);
    }
    void *find(const char *name) override {
        PROC p = wglGetProcAddress(name);
        auto value = reinterpret_cast<std::intptr_t>(p);
        // (The oldest functions are the library's own.)
        if (value >= -1 && value <= 3) p = GetProcAddress(library_, name);
        return reinterpret_cast<void *>(p);
    }
    bool tells_reset() const noexcept override { return tells_reset_; }

private:
    WindowSystem &system_;
    HMODULE library_ = nullptr;
    HGLRC context_ = nullptr;
    HDC dc_ = nullptr;
    int format_ = 0;
    bool tells_reset_ = false;
    BOOL(WINAPI *swap_interval_)(int) = nullptr;
};

}  // namespace

std::unique_ptr<GlContext> make_gl_context(WindowSystem &system) {
    auto c = std::make_unique<Wgl>(system);
    if (!c->start()) return nullptr;
    return c;
}

}  // namespace finlet::render
