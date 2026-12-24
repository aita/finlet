#if defined(_WIN32)
#define _CRT_SECURE_NO_WARNINGS    // (getenv)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include "check.hpp"
#include "finlet/renderers.hpp"

using namespace finlet;

namespace {

/* Those that are built. */
constexpr RendererKind kinds[] = {
#if defined(FINLET_HAS_OPENGL)
    RendererKind::opengl,
#endif
#if defined(FINLET_HAS_DIRECT3D11)
    RendererKind::direct3d11,
#endif
#if defined(FINLET_HAS_VULKAN)
    RendererKind::vulkan,
#endif
};

/* A function of OpenGL, as a program that uses it beside Finlet finds it. */
void *gl_function(const char *name) {
#if defined(_WIN32)
    HMODULE lib = GetModuleHandleW(L"opengl32.dll");
    auto from_context = reinterpret_cast<PROC(WINAPI *)(const char *)>(GetProcAddress(lib, "wglGetProcAddress"));
    PROC p = from_context(name);
    return reinterpret_cast<void *>(p ? p : GetProcAddress(lib, name));
#else
    void *lib = dlopen("libGL.so.1", RTLD_NOW);
    return dlsym(lib, name);
#endif
}
#if defined(_WIN32)
#define GL_CALL __stdcall
#else
#define GL_CALL
#endif
const char *name_of(RendererKind k) {
    return k == RendererKind::opengl ? "OpenGL" : k == RendererKind::vulkan ? "Vulkan" : "Direct3D 11";
}

struct Picture {
    Vector<std::uint8_t> pixels;
    std::uint32_t width = 0, height = 0;
    /* RRGGBBAA, or 0xDEAD outside. */
    std::uint32_t at(int x, int y) const {
        if (x < 0 || y < 0 || x >= static_cast<int>(width) || y >= static_cast<int>(height)) return 0xDEAD;
        const std::uint8_t *p = pixels.data() + (std::size_t{width} * static_cast<unsigned>(y) + static_cast<unsigned>(x)) * 4;
        return static_cast<std::uint32_t>(p[0]) << 24 | static_cast<std::uint32_t>(p[1]) << 16 |
               static_cast<std::uint32_t>(p[2]) << 8 | p[3];
    }
};
bool near_color(std::uint32_t a, std::uint32_t b, int by = 2) {
    for (int i = 0; i < 32; i += 8)
        if (std::abs(static_cast<int>(a >> i & 255) - static_cast<int>(b >> i & 255)) > by) return false;
    return true;
}
#define CHECK_COLOR(picture, x, y, color)                                                            \
    do {                                                                                             \
        std::uint32_t got_ = (picture).at(x, y);                                                     \
        if (!near_color(got_, color)) std::printf("  (%d, %d) is %08x, not %08x\n", x, y, got_, color); \
        CHECK(near_color(got_, color));                                                              \
    } while (false)

struct Fixture {
    static constexpr float away = -8000.0f;
    static bool needed() { return std::getenv("FINLET_NEED_RENDERERS") != nullptr; }
    std::unique_ptr<WindowSystem> system;
    std::unique_ptr<WindowRenderer> renderer;

    /* Of 100 x 80 framebuffer pixels, whatever the screen's scale. On the user's desktop, the only
       one where OpenGL and Vulkan work, but outside its screens, and of the kind that never takes
       the keyboard. With FINLET_NEED_RENDERERS set a renderer that does not start is a failure. */
    explicit Fixture(RendererKind kind) {
        system = make_window_system();
        if (!system) {
            std::printf("  no windows here: not tested\n");
            CHECK(!needed());
            return;
        }
        CHECK(system->open({.rect = {away, away, 100, 80}, .popup = true}));
        resize(100, 80);
        RendererOptions options;
        options.vsync = false;
        options.clear_color[2] = 1.0f;    // blue
        renderer = make_renderer(*system, kind, options);
        if (!renderer) {
            std::printf("  no %s here: not tested\n", name_of(kind));
            CHECK(!needed());
        }
        else CHECK(renderer->kind() == kind);
        for (Event e; system->poll(e);) {}
    }
    ~Fixture() { renderer.reset(); }
    explicit operator bool() const { return renderer != nullptr; }

    void resize(float width, float height) {
        float s = system->window_scale(0);
        system->set_window_rect(0, {away, away, width / s, height / s});
    }
    DrawData data(const DrawList &list, WindowId window = 0, float scale = 1.0f) {
        DrawData d;
        d.window = window;
        d.size = system->window_size(window);
        d.scale = scale;
        d.lists.push_back(&list);
        return d;
    }
    Picture shot(WindowId window = 0) {
        Picture p;
        CHECK(renderer->capture(window, p.pixels, p.width, p.height));
        return p;
    }
    Picture draw(const DrawList &list, const Vector<TextureRequest> &textures = {}, float scale = 1.0f) {
        Frame f;
        f.textures = textures;
        f.windows.push_back(data(list, 0, scale));
        renderer->render(f);
        return shot();
    }
};

TextureRequest create(std::uint64_t id, TextureFormat format, std::uint32_t w, std::uint32_t h, const std::uint8_t *pixels) {
    TextureRequest r;
    r.id = TextureId::finlet_texture(id);
    r.format = format;
    r.width = w;
    r.height = h;
    r.pixels = pixels;
    r.row_bytes = w * (format == TextureFormat::rgba8 ? 4 : 1);
    return r;
}

Color rgba(float r, float g, float b, float a) {
    auto byte = [](float v) { return static_cast<std::uint8_t>(std::lround(v * 255.0f)); };
    return Color{byte(r), byte(g), byte(b), byte(a)};
}

/* Everything a list can hold, in 100 x 80. */
void scene(DrawList &l) {
    l.fill_rect(rect(10, 10, 20, 20), rgba(1, 0, 0, 1));
    l.fill_rect(rect(20, 20, 20, 20), rgba(0, 1, 0, 0.5f));
    l.push_clip(rect(60, 10, 10, 10));
    l.fill_rect(rect(50, 0, 40, 40), rgba(1, 1, 1, 1));
    l.pop_clip();
    l.fill_rounded_rect(rect(50, 40, 40, 30), 10, rgba(1, 1, 0, 1));
    l.line(vec2(5, 75), vec2(45, 50), 3, rgba(1, 0, 1, 1));
    l.image(rect(10, 50, 8, 8), TextureId::finlet_texture(1));
    l.image(rect(30, 60, 8, 8), TextureId::finlet_texture(2), vec2(0, 0), vec2(1, 1), rgba(1, 0, 0, 1));
}

const std::uint8_t quarters[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255, 255, 255};
const std::uint8_t coverage[] = {0, 255, 255, 128};

Vector<TextureRequest> scene_textures() {
    Vector<TextureRequest> t;
    t.push_back(create(1, TextureFormat::rgba8, 2, 2, quarters));
    t.back().filter = TextureFilter::nearest;
    t.push_back(create(2, TextureFormat::a8, 2, 2, coverage));
    t.back().filter = TextureFilter::nearest;
    return t;
}

}  // namespace

TEST(shapes_and_textures_are_drawn) {
    for (RendererKind kind : kinds) {
        Fixture f(kind);
        if (!f) continue;
        std::printf("  %s: %s\n", name_of(kind), f.renderer->device_name());
        DrawList l;
        scene(l);
        Picture p = f.draw(l, scene_textures());
        CHECK_EQ(p.width, 100);
        CHECK_EQ(p.height, 80);
        CHECK_COLOR(p, 1, 1, 0x0000FFFF);
        CHECK_COLOR(p, 15, 15, 0xFF0000FF);
        CHECK_COLOR(p, 25, 25, 0x808000FF);     // half green over red
        CHECK_COLOR(p, 35, 35, 0x008080FF);     // and over blue
        CHECK_COLOR(p, 60, 10, 0xFFFFFFFF);     // the clip, to the pixel
        CHECK_COLOR(p, 69, 19, 0xFFFFFFFF);
        CHECK_COLOR(p, 59, 10, 0x0000FFFF);
        CHECK_COLOR(p, 70, 19, 0x0000FFFF);
        CHECK_COLOR(p, 70, 55, 0xFFFF00FF);
        CHECK_COLOR(p, 50, 40, 0x0000FFFF);     // the corner is round
        CHECK_COLOR(p, 11, 51, 0xFF0000FF);     // a texture's four pixels
        CHECK_COLOR(p, 16, 51, 0x00FF00FF);
        CHECK_COLOR(p, 11, 56, 0x0000FFFF);     // clear
        CHECK_COLOR(p, 16, 56, 0xFFFFFFFF);
        CHECK_COLOR(p, 31, 61, 0x0000FFFF);     // coverage in red
        CHECK_COLOR(p, 36, 61, 0xFF0000FF);
        CHECK_COLOR(p, 36, 66, 0x80007FFF);
        // The round corner's edge is smoothed.
        bool between = false;
        for (int x = 50; x < 60; ++x)
            for (int y = 40; y < 50; ++y) {
                std::uint32_t red = p.at(x, y) >> 24;
                between = between || (red > 20 && red < 235);
            }
        CHECK(between);
    }
}

TEST(the_renderers_draw_the_same) {
    Picture first;
    for (RendererKind kind : kinds) {
        Fixture f(kind);
        if (!f) continue;
        DrawList l;
        scene(l);
        Picture p = f.draw(l, scene_textures());
        if (first.pixels.empty()) {
            first = p;
            continue;
        }
        CHECK(p.pixels.size() == first.pixels.size());
        if (p.pixels.size() != first.pixels.size()) continue;
        // (Edges may take other samples from one to the next, by a pixel of the edge.)
        int different = 0;
        for (std::size_t i = 0; i < p.pixels.size(); i += 4)
            for (std::size_t c = 0; c < 4; ++c)
                if (std::abs(p.pixels[i + c] - first.pixels[i + c]) > 70) {
                    ++different;
                    break;
                }
        CHECK(different <= 4);
    }
}

TEST(textures_change_and_go) {
    for (RendererKind kind : kinds) {
        Fixture f(kind);
        if (!f) continue;
        DrawList l;
        l.image(rect(0, 0, 40, 40), TextureId::finlet_texture(1));
        std::vector<std::uint8_t> red(4 * 4 * 4);
        for (std::size_t i = 0; i < red.size(); i += 4) red[i] = red[i + 3] = 255;
        Vector<TextureRequest> t{create(1, TextureFormat::rgba8, 4, 4, red.data())};
        t[0].filter = TextureFilter::nearest;
        CHECK_COLOR(f.draw(l, t), 35, 35, 0xFF0000FF);
        CHECK_COLOR(f.draw(l), 35, 35, 0xFF0000FF);               // it stays
        // One pixel of a bigger picture: rows are row_bytes apart.
        std::vector<std::uint8_t> big(10 * 2 * 4, 0);
        big[10 * 4 + 1] = big[10 * 4 + 3] = 255;                  // green, the second row's first
        TextureRequest u = create(1, TextureFormat::rgba8, 1, 2, big.data());
        u.kind = TextureRequest::Kind::update;
        u.x = 3;
        u.y = 2;
        u.row_bytes = 40;
        Picture p = f.draw(l, {u});
        CHECK_COLOR(p, 35, 25, 0x0000FFFF);                       // clear now
        CHECK_COLOR(p, 35, 35, 0x00FF00FF);
        CHECK_COLOR(p, 25, 35, 0xFF0000FF);
        u.x = 4;                                                  // outside: nothing
        CHECK_COLOR(f.draw(l, {u}), 35, 25, 0x0000FFFF);
        // The same id again, with another size and format.
        const std::uint8_t white = 255;
        CHECK_COLOR(f.draw(l, {create(1, TextureFormat::a8, 1, 1, &white)}), 35, 35, 0xFFFFFFFF);
        TextureRequest gone;
        gone.kind = TextureRequest::Kind::destroy;
        gone.id = TextureId::finlet_texture(1);
        CHECK_COLOR(f.draw(l, {gone}), 35, 35, 0x0000FFFF);       // not drawn
        // Many frames with changes, more than are in flight.
        for (int i = 0; i < 20; ++i) f.draw(l, {create(1, TextureFormat::rgba8, 4, 4, red.data())});
        CHECK_COLOR(f.shot(), 35, 35, 0xFF0000FF);
    }
}

TEST(a_scale_makes_logical_pixels_larger) {
    for (RendererKind kind : kinds) {
        Fixture f(kind);
        if (!f) continue;
        DrawList l;
        l.push_clip(rect(0, 0, 20.25f, 20));
        l.fill_rect(rect(10, 10, 20, 20), rgba(1, 0, 0, 1));
        Picture p = f.draw(l, {}, 2.0f);
        CHECK_COLOR(p, 19, 25, 0x0000FFFF);
        CHECK_COLOR(p, 20, 25, 0xFF0000FF);
        CHECK_COLOR(p, 40, 39, 0xFF0000FF);     // the clip goes out to whole pixels
        CHECK_COLOR(p, 41, 39, 0x0000FFFF);
        CHECK_COLOR(p, 30, 40, 0x0000FFFF);
    }
}

TEST(windows_come_change_size_and_go) {
    for (RendererKind kind : kinds) {
        Fixture f(kind);
        if (!f) continue;
        DrawList red, green;
        red.fill_rect(rect(0, 0, 1000, 1000), rgba(1, 0, 0, 1));
        green.fill_rect(rect(0, 0, 50, 1000), rgba(0, 1, 0, 1));
        f.draw(red);
        for (float width : {150.0f, 60.0f, 300.0f}) {
            f.resize(width, 90);
            Picture p = f.draw(green);
            CHECK_EQ(p.width, width);
            CHECK_COLOR(p, 49, 85, 0x00FF00FF);
            CHECK_COLOR(p, 50, 85, 0x0000FFFF);
        }
        for (int i = 0; i < 3; ++i) {
            WindowId w = f.system->create_window({.rect = {5, 5, 100, 80}, .parent = 0, .popup = true});
            CHECK(w != 0);
            Frame frame;
            frame.windows.push_back(f.data(green));
            frame.windows.push_back(f.data(red, w));
            f.renderer->render(frame);
            f.renderer->render(frame);
            CHECK_COLOR(f.shot(w), 60, 50, 0xFF0000FF);
            CHECK_COLOR(f.shot(0), 60, 50, 0x0000FFFF);
            f.renderer->forget_window(w);
            f.system->destroy_window(w);
            f.renderer->render(frame);          // a window that is gone is not drawn
        }
        CHECK_COLOR(f.draw(red), 60, 50, 0xFF0000FF);
        CHECK(!f.renderer->lost());
        Picture none;
        CHECK(!f.renderer->capture(77, none.pixels, none.width, none.height));
        f.renderer->options.vsync = true;       // it may change
        CHECK_COLOR(f.draw(green), 10, 50, 0x00FF00FF);
    }
}

TEST(there_is_a_renderer) {
    Fixture f(kinds[0]);
    if (!f) return;
    f.renderer.reset();
    f.renderer = make_renderer(*f.system);
    CHECK(f.renderer != nullptr);
    CHECK(f.renderer && f.renderer->kind() != RendererKind::automatic);
}

/* (A card cannot be reset for a test: that the context was made to tell of it is what shows.) */
TEST(opengl_asks_to_hear_of_a_reset) {
    Fixture f(RendererKind::opengl);
    if (!f) return;
    DrawList l;
    scene(l);
    f.draw(l, scene_textures());
    auto get = reinterpret_cast<void(GL_CALL *)(unsigned, int *)>(gl_function("glGetIntegerv"));
    auto error = reinterpret_cast<unsigned(GL_CALL *)()>(gl_function("glGetError"));
    while (error() != 0) {}
    int strategy = 0;
    get(0x8256, &strategy);    // GL_RESET_NOTIFICATION_STRATEGY
    if (error() != 0) return std::printf("  the driver does not tell of a reset\n"), void();
    if (strategy != 0x8252) std::printf("  the driver tells of no reset\n");    // GL_LOSE_CONTEXT_ON_RESET
#if defined(_WIN32)
    CHECK(strategy == 0x8252 || !Fixture::needed());
#endif
    CHECK(!f.renderer->lost());
}

/* A program that draws in the same context, and leaves it as it likes. */
TEST(opengl_does_not_mind_what_the_program_left) {
    Fixture f(RendererKind::opengl);
    if (!f) return;
    DrawList l;
    scene(l);
    const Picture clean = f.draw(l, scene_textures());
    auto find = [](const char *name) { return gl_function(name); };
    using One = void(GL_CALL *)(unsigned);
    using Two = void(GL_CALL *)(unsigned, unsigned);
    using Mask = void(GL_CALL *)(unsigned char, unsigned char, unsigned char, unsigned char);
    using Make = void(GL_CALL *)(int, unsigned *);
    using Set = void(GL_CALL *)(unsigned, unsigned, int);
    using Store = void(GL_CALL *)(unsigned, int);
    auto make_samplers = reinterpret_cast<Make>(find("glGenSamplers"));
    auto make_buffers = reinterpret_cast<Make>(find("glGenBuffers"));
    auto bind_sampler = reinterpret_cast<Two>(find("glBindSampler"));
    auto bind_buffer = reinterpret_cast<Two>(find("glBindBuffer"));
    auto equation = reinterpret_cast<One>(find("glBlendEquation"));
    auto mask = reinterpret_cast<Mask>(find("glColorMask"));
    auto set = reinterpret_cast<Set>(find("glSamplerParameteri"));
    auto store = reinterpret_cast<Store>(find("glPixelStorei"));
    auto enable = reinterpret_cast<One>(find("glEnable"));
    auto active = reinterpret_cast<One>(find("glActiveTexture"));
    CHECK(make_samplers && make_buffers && bind_sampler && bind_buffer && equation && mask && set && store && enable && active);
    unsigned sampler = 0, buffer = 0;
    make_samplers(1, &sampler);
    make_buffers(1, &buffer);
    set(sampler, 0x2801, 0x2703);    // mipmaps, which the textures lack: they would be black
    bind_sampler(0, sampler);
    bind_buffer(0x88EC, buffer);     // the pixels would be read from it
    bind_buffer(0x88EB, buffer);
    store(0x0CF4, 1);
    equation(0x800B);                // reverse subtract
    mask(0, 1, 0, 0);
    enable(0x8C89);                  // no rasterizer
    active(0x84C3);
    const Picture p = f.draw(l, scene_textures());
    CHECK(p.pixels == clean.pixels);
}
