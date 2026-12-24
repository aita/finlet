// The OpenGL 3.3 renderer. Its context comes from WGL.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstddef>
#include <cstring>

#include "common.hpp"

namespace finlet::render {

namespace {

// ---- OpenGL's names, for the few this uses ----

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLfloat = float;
using GLboolean = unsigned char;
using GLbitfield = unsigned int;
using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;
using GLubyte = unsigned char;

constexpr GLenum gl_triangles = 0x0004, gl_one = 1, gl_one_minus_src_alpha = 0x0303, gl_blend = 0x0BE2,
                 gl_scissor_test = 0x0C11, gl_depth_test = 0x0B71, gl_cull_face = 0x0B44, gl_stencil_test = 0x0B90,
                 gl_framebuffer_srgb = 0x8DB9, gl_unpack_row_length = 0x0CF2, gl_unpack_alignment = 0x0CF5,
                 gl_pack_alignment = 0x0D05, gl_texture_2d = 0x0DE1, gl_unsigned_byte = 0x1401,
                 gl_unsigned_int = 0x1405, gl_float = 0x1406, gl_red = 0x1903, gl_rgba = 0x1908, gl_nearest = 0x2600,
                 gl_linear = 0x2601, gl_texture_mag_filter = 0x2800, gl_texture_min_filter = 0x2801,
                 gl_texture_wrap_s = 0x2802, gl_texture_wrap_t = 0x2803, gl_clamp_to_edge = 0x812F, gl_rgba8 = 0x8058,
                 gl_r8 = 0x8229, gl_texture0 = 0x84C0, gl_array_buffer = 0x8892, gl_element_array_buffer = 0x8893,
                 gl_stream_draw = 0x88E0, gl_fragment_shader = 0x8B30, gl_vertex_shader = 0x8B31,
                 gl_compile_status = 0x8B81, gl_link_status = 0x8B82, gl_read_framebuffer = 0x8CA8,
                 gl_draw_framebuffer = 0x8CA9, gl_framebuffer = 0x8D40, gl_renderbuffer = 0x8D41,
                 gl_color_attachment0 = 0x8CE0, gl_framebuffer_complete = 0x8CD5, gl_color_buffer_bit = 0x4000,
                 gl_max_samples = 0x8D57, gl_func_add = 0x8006, gl_pixel_unpack_buffer = 0x88EC,
                 gl_pixel_pack_buffer = 0x88EB, gl_unpack_skip_rows = 0x0CF3, gl_unpack_skip_pixels = 0x0CF4,
                 gl_color_logic_op = 0x0BF2, gl_rasterizer_discard = 0x8C89, gl_front_and_back = 0x0408, gl_fill = 0x1B02,
                 gl_renderer = 0x1F01;

#define FINLET_GL(X)                                                                                             \
    X(void, ActiveTexture, (GLenum))                                                                             \
    X(void, AttachShader, (GLuint, GLuint))                                                                      \
    X(void, BindBuffer, (GLenum, GLuint))                                                                        \
    X(void, BindFramebuffer, (GLenum, GLuint))                                                                   \
    X(void, BindRenderbuffer, (GLenum, GLuint))                                                                  \
    X(void, BindSampler, (GLuint, GLuint))                                                                       \
    X(void, BindTexture, (GLenum, GLuint))                                                                       \
    X(void, BlendEquation, (GLenum))                                                                             \
    X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean))                                             \
    X(void, PolygonMode, (GLenum, GLenum))                                                                       \
    X(void, BindVertexArray, (GLuint))                                                                           \
    X(void, BlendFunc, (GLenum, GLenum))                                                                         \
    X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))       \
    X(void, BufferData, (GLenum, GLsizeiptr, const void *, GLenum))                                              \
    X(GLenum, CheckFramebufferStatus, (GLenum))                                                                  \
    X(void, Clear, (GLbitfield))                                                                                 \
    X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat))                                                    \
    X(void, CompileShader, (GLuint))                                                                             \
    X(GLuint, CreateProgram, ())                                                                                 \
    X(GLuint, CreateShader, (GLenum))                                                                            \
    X(void, DeleteBuffers, (GLsizei, const GLuint *))                                                            \
    X(void, DeleteFramebuffers, (GLsizei, const GLuint *))                                                       \
    X(void, DeleteProgram, (GLuint))                                                                             \
    X(void, DeleteRenderbuffers, (GLsizei, const GLuint *))                                                      \
    X(void, DeleteShader, (GLuint))                                                                              \
    X(void, DeleteTextures, (GLsizei, const GLuint *))                                                           \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint *))                                                       \
    X(void, Disable, (GLenum))                                                                                   \
    X(void, DrawElements, (GLenum, GLsizei, GLenum, const void *))                                               \
    X(void, Enable, (GLenum))                                                                                    \
    X(void, EnableVertexAttribArray, (GLuint))                                                                   \
    X(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint))                                           \
    X(void, GenBuffers, (GLsizei, GLuint *))                                                                     \
    X(void, GenFramebuffers, (GLsizei, GLuint *))                                                                \
    X(void, GenRenderbuffers, (GLsizei, GLuint *))                                                               \
    X(void, GenTextures, (GLsizei, GLuint *))                                                                    \
    X(void, GenVertexArrays, (GLsizei, GLuint *))                                                                \
    X(void, GetIntegerv, (GLenum, GLint *))                                                                      \
    X(void, GetProgramiv, (GLuint, GLenum, GLint *))                                                             \
    X(void, GetShaderiv, (GLuint, GLenum, GLint *))                                                              \
    X(const GLubyte *, GetString, (GLenum))                                                                      \
    X(GLint, GetUniformLocation, (GLuint, const GLchar *))                                                       \
    X(void, LinkProgram, (GLuint))                                                                               \
    X(void, PixelStorei, (GLenum, GLint))                                                                        \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))                                \
    X(void, RenderbufferStorageMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei))                         \
    X(void, Scissor, (GLint, GLint, GLsizei, GLsizei))                                                           \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))                               \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))           \
    X(void, TexParameteri, (GLenum, GLenum, GLint))                                                              \
    X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *))        \
    X(void, Uniform1f, (GLint, GLfloat))                                                                         \
    X(void, Uniform2f, (GLint, GLfloat, GLfloat))                                                                \
    X(void, UseProgram, (GLuint))                                                                                \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))                      \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei))

struct Functions {
#define X(result, name, parameters) result(APIENTRY *name) parameters = nullptr;
    FINLET_GL(X)
#undef X
};

constexpr const char *vertex_source = R"(#version 330 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 color;
uniform vec2 scale;
out vec2 frag_uv;
out vec4 frag_color;
void main() {
    frag_uv = uv;
    frag_color = color;
    gl_Position = vec4(position.x * scale.x - 1.0, 1.0 - position.y * scale.y, 0.0, 1.0);
}
)";
constexpr const char *fragment_source = R"(#version 330 core
in vec2 frag_uv;
in vec4 frag_color;
uniform sampler2D image;
uniform float coverage;
layout(location = 0) out vec4 result;
void main() {
    vec4 texel = texture(image, frag_uv);
    result = frag_color * mix(texel, texel.rrrr, coverage);
}
)";

class OpenGl final : public WindowRenderer {
public:
    explicit OpenGl(WindowSystem &system) : system_(system) {}
    ~OpenGl() override;
    bool start();

    RendererKind kind() const noexcept override { return RendererKind::opengl; }
    const char *device_name() const noexcept override { return name_ ? name_ : ""; }
    void render(const Frame &frame) override;
    void forget_window(WindowId window) override;
    bool lost() const noexcept override { return lost_; }
    bool capture(WindowId window, Vector<std::uint8_t> &pixels, std::uint32_t &width, std::uint32_t &height) override;
    void *native_device() const noexcept override { return nullptr; }

private:
    struct Texture {
        GLuint name = 0;
        TextureFormat format = TextureFormat::rgba8;
        std::uint32_t width = 0, height = 0;
    };
    /* What a window is drawn into, before it is shown. */
    struct Target {
        HDC dc = nullptr;
        GLuint framebuffer = 0, color = 0;
        std::uint32_t width = 0, height = 0;
    };

    bool use(WindowId window, HDC &dc);
    bool load();
    bool build();
    void apply(const TextureRequest &r);
    void draw(const DrawData &d);
    void look_for_loss();

    WindowSystem &system_;
    Functions gl;
    HMODULE library_ = nullptr;
    HGLRC context_ = nullptr;
    int format_ = 0;
    BOOL(WINAPI *swap_interval_)(int) = nullptr;
    GLenum(APIENTRY *reset_status_)() = nullptr;    // null: the driver does not tell
    bool lost_ = false;
    const char *name_ = nullptr;
    GLint samples_ = 4;
    GLuint program_ = 0, vertex_array_ = 0, vertices_ = 0, indices_ = 0, white_ = 0;
    GLint scale_at_ = -1, coverage_at_ = -1;
    Map<std::uint64_t, Texture> textures_;
    Map<WindowId, Target> targets_;
};

/* Makes the context current on a window. Every window gets the main one's pixel format. */
bool OpenGl::use(WindowId window, HDC &dc) {
    auto hwnd = static_cast<HWND>(system_.native(window).window);
    if (!hwnd) return false;
    dc = GetDC(hwnd);    // (the window's own: it is not given back)
    if (GetPixelFormat(dc) == 0) {
        PIXELFORMATDESCRIPTOR p{};
        p.nSize = sizeof p;
        p.nVersion = 1;
        p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        p.iPixelType = PFD_TYPE_RGBA;
        p.cColorBits = 24;
        p.cAlphaBits = 8;
        if (format_ == 0) format_ = ChoosePixelFormat(dc, &p);
        if (format_ == 0 || !SetPixelFormat(dc, format_, &p)) return false;
    }
    return !context_ || wglMakeCurrent(dc, context_);
}

bool OpenGl::load() {
    auto find = [this](const char *name) {
        PROC p = wglGetProcAddress(name);
        auto value = reinterpret_cast<std::intptr_t>(p);
        // (The oldest functions are the library's own.)
        if (value >= -1 && value <= 3) p = GetProcAddress(library_, name);
        return p;
    };
    bool all = true;
#define X(result, name, parameters)                                                                \
    gl.name = reinterpret_cast<result(APIENTRY *) parameters>(                                     \
        reinterpret_cast<void *>(find("gl" #name)));                                               \
    all = all && gl.name;
    FINLET_GL(X)
#undef X
    swap_interval_ = reinterpret_cast<BOOL(WINAPI *)(int)>(reinterpret_cast<void *>(find("wglSwapIntervalEXT")));
    for (const char *name : {"glGetGraphicsResetStatus", "glGetGraphicsResetStatusARB", "glGetGraphicsResetStatusKHR"})
        if (!reset_status_)
            reset_status_ = reinterpret_cast<GLenum(APIENTRY *)()>(reinterpret_cast<void *>(find(name)));
    return all;
}

bool OpenGl::start() {
    library_ = LoadLibraryExW(L"opengl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HDC dc = nullptr;
    if (!library_ || !use(0, dc)) return false;
    // A plain context first: only from it can a core one be asked for.
    HGLRC plain = wglCreateContext(dc);
    if (!plain || !wglMakeCurrent(dc, plain)) {
        if (plain) wglDeleteContext(plain);
        return false;
    }
    using Create = HGLRC(WINAPI *)(HDC, HGLRC, const int *);
    auto create = reinterpret_cast<Create>(reinterpret_cast<void *>(wglGetProcAddress("wglCreateContextAttribsARB")));
    // Version 3.3, core profile; one that tells when it is lost, where the driver has such.
    const int attributes[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0x2094, 0x4, 0x8256, 0x8252, 0};
    const int plainer[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};
    context_ = create ? create(dc, nullptr, attributes) : nullptr;
    if (create && !context_) context_ = create(dc, nullptr, plainer);
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(plain);
    if (!context_ || !wglMakeCurrent(dc, context_) || !load()) return false;
    name_ = reinterpret_cast<const char *>(gl.GetString(gl_renderer));
    GLint most = 0;
    gl.GetIntegerv(gl_max_samples, &most);
    samples_ = std::min(4, most);
    return build();
}

bool OpenGl::build() {
    auto compile = [this](GLenum type, const char *source) {
        GLuint s = gl.CreateShader(type);
        gl.ShaderSource(s, 1, &source, nullptr);
        gl.CompileShader(s);
        return s;
    };
    GLuint v = compile(gl_vertex_shader, vertex_source), f = compile(gl_fragment_shader, fragment_source);
    program_ = gl.CreateProgram();
    gl.AttachShader(program_, v);
    gl.AttachShader(program_, f);
    gl.LinkProgram(program_);
    gl.DeleteShader(v);
    gl.DeleteShader(f);
    GLint linked = 0;
    gl.GetProgramiv(program_, gl_link_status, &linked);
    if (!linked) return false;
    scale_at_ = gl.GetUniformLocation(program_, "scale");
    coverage_at_ = gl.GetUniformLocation(program_, "coverage");
    gl.GenVertexArrays(1, &vertex_array_);
    gl.GenBuffers(1, &vertices_);
    gl.GenBuffers(1, &indices_);
    gl.BindVertexArray(vertex_array_);
    gl.BindBuffer(gl_array_buffer, vertices_);
    gl.BindBuffer(gl_element_array_buffer, indices_);
    auto at = [](std::size_t offset) { return reinterpret_cast<const void *>(offset); };
    gl.VertexAttribPointer(0, 2, gl_float, 0, sizeof(Vertex), at(offsetof(Vertex, pos)));
    gl.VertexAttribPointer(1, 2, gl_float, 0, sizeof(Vertex), at(offsetof(Vertex, uv)));
    gl.VertexAttribPointer(2, 4, gl_unsigned_byte, 1, sizeof(Vertex), at(offsetof(Vertex, color)));
    for (GLuint i = 0; i < 3; ++i) gl.EnableVertexAttribArray(i);
    const std::uint32_t white = 0xFFFFFFFF;
    gl.GenTextures(1, &white_);
    gl.BindTexture(gl_texture_2d, white_);
    gl.TexParameteri(gl_texture_2d, gl_texture_min_filter, static_cast<GLint>(gl_nearest));
    gl.TexImage2D(gl_texture_2d, 0, static_cast<GLint>(gl_rgba8), 1, 1, 0, gl_rgba, gl_unsigned_byte, &white);
    return true;
}

OpenGl::~OpenGl() {
    HDC dc = nullptr;
    if (context_ && use(0, dc)) {
        for (auto &[id, t] : textures_) gl.DeleteTextures(1, &t.name);
        for (auto &[id, t] : targets_) {
            gl.DeleteFramebuffers(1, &t.framebuffer);
            gl.DeleteRenderbuffers(1, &t.color);
        }
        gl.DeleteTextures(1, &white_);
        gl.DeleteBuffers(1, &vertices_);
        gl.DeleteBuffers(1, &indices_);
        gl.DeleteVertexArrays(1, &vertex_array_);
        gl.DeleteProgram(program_);
    }
    wglMakeCurrent(nullptr, nullptr);
    if (context_) wglDeleteContext(context_);
    if (library_) FreeLibrary(library_);
}

void OpenGl::forget_window(WindowId window) {
    auto it = targets_.find(window);
    if (it == targets_.end()) return;
    HDC dc = nullptr;
    if (use(0, dc)) {
        gl.DeleteFramebuffers(1, &it->second.framebuffer);
        gl.DeleteRenderbuffers(1, &it->second.color);
    }
    targets_.erase(it);
}

void OpenGl::apply(const TextureRequest &r) {
    if (r.id.owner != TextureId::Owner::finlet) return;
    if (r.kind != TextureRequest::Kind::update)
        if (auto it = textures_.find(r.id.value); it != textures_.end()) {
            gl.DeleteTextures(1, &it->second.name);
            textures_.erase(it);
        }
    if (r.kind == TextureRequest::Kind::destroy) return;
    GLenum layout = r.format == TextureFormat::rgba8 ? gl_rgba : gl_red;
    gl.BindBuffer(gl_pixel_unpack_buffer, 0);    // (what the program may have left)
    gl.PixelStorei(gl_unpack_skip_rows, 0);
    gl.PixelStorei(gl_unpack_skip_pixels, 0);
    gl.ActiveTexture(gl_texture0);
    gl.PixelStorei(gl_unpack_alignment, 1);
    gl.PixelStorei(gl_unpack_row_length, static_cast<GLint>(r.row_bytes / pixel_bytes(r.format)));
    if (r.kind == TextureRequest::Kind::create) {
        Texture t{0, r.format, r.width, r.height};
        gl.GenTextures(1, &t.name);
        gl.BindTexture(gl_texture_2d, t.name);
        auto filter = static_cast<GLint>(r.filter == TextureFilter::nearest ? gl_nearest : gl_linear);
        gl.TexParameteri(gl_texture_2d, gl_texture_min_filter, static_cast<GLint>(gl_linear));
        gl.TexParameteri(gl_texture_2d, gl_texture_mag_filter, filter);
        gl.TexParameteri(gl_texture_2d, gl_texture_wrap_s, static_cast<GLint>(gl_clamp_to_edge));
        gl.TexParameteri(gl_texture_2d, gl_texture_wrap_t, static_cast<GLint>(gl_clamp_to_edge));
        gl.TexImage2D(gl_texture_2d, 0, static_cast<GLint>(layout == gl_rgba ? gl_rgba8 : gl_r8),
                      static_cast<GLsizei>(r.width), static_cast<GLsizei>(r.height), 0, layout, gl_unsigned_byte,
                      r.pixels);
        textures_[r.id.value] = t;
    } else if (auto it = textures_.find(r.id.value);
               it != textures_.end() && r.pixels && fits(r, it->second.width, it->second.height)) {
        gl.BindTexture(gl_texture_2d, it->second.name);
        gl.TexSubImage2D(gl_texture_2d, 0, static_cast<GLint>(r.x), static_cast<GLint>(r.y),
                         static_cast<GLsizei>(r.width), static_cast<GLsizei>(r.height), layout, gl_unsigned_byte,
                         r.pixels);
    }
    gl.PixelStorei(gl_unpack_row_length, 0);
}

void OpenGl::draw(const DrawData &d) {
    HDC dc = nullptr;
    WindowSystem::Pixels size = system_.framebuffer_size(d.window);
    if (size.width == 0 || size.height == 0 || !use(d.window, dc)) return;
    auto width = static_cast<GLsizei>(size.width), height = static_cast<GLsizei>(size.height);
    Target &t = targets_[d.window];
    t.dc = dc;
    if (t.width != size.width || t.height != size.height) {
        if (!t.framebuffer) {
            gl.GenFramebuffers(1, &t.framebuffer);
            gl.GenRenderbuffers(1, &t.color);
        }
        gl.BindRenderbuffer(gl_renderbuffer, t.color);
        gl.RenderbufferStorageMultisample(gl_renderbuffer, samples_, gl_rgba8, width, height);
        gl.BindFramebuffer(gl_framebuffer, t.framebuffer);
        gl.FramebufferRenderbuffer(gl_framebuffer, gl_color_attachment0, gl_renderbuffer, t.color);
        t.width = size.width;
        t.height = size.height;
    }
    gl.BindFramebuffer(gl_framebuffer, t.framebuffer);
    gl.Viewport(0, 0, width, height);
    gl.Disable(gl_scissor_test);
    gl.Disable(gl_rasterizer_discard);
    gl.ColorMask(1, 1, 1, 1);
    const float *c = options.clear_color;
    gl.ClearColor(c[0] * c[3], c[1] * c[3], c[2] * c[3], c[3]);
    gl.Clear(gl_color_buffer_bit);

    // (A program may have used the context between frames.)
    gl.Enable(gl_scissor_test);
    gl.Enable(gl_blend);
    gl.BlendEquation(gl_func_add);
    gl.BlendFunc(gl_one, gl_one_minus_src_alpha);
    gl.PolygonMode(gl_front_and_back, gl_fill);
    gl.BindSampler(0, 0);
    for (GLenum off : {gl_depth_test, gl_cull_face, gl_stencil_test, gl_framebuffer_srgb, gl_color_logic_op}) gl.Disable(off);
    gl.UseProgram(program_);
    basic::Vec2 scale = projection(d, size.width, size.height);
    gl.Uniform2f(scale_at_, scale.x, scale.y);
    gl.ActiveTexture(gl_texture0);
    gl.BindVertexArray(vertex_array_);
    gl.BindBuffer(gl_array_buffer, vertices_);
    float pixels = d.scale > 0.0f ? d.scale : 1.0f;
    for (const DrawList *list : d.lists) {
        if (!list || list->commands().empty()) continue;
        auto v = list->vertices();
        auto i = list->indices();
        gl.BufferData(gl_array_buffer, static_cast<GLsizeiptr>(v.size_bytes()), v.data(), gl_stream_draw);
        gl.BufferData(gl_element_array_buffer, static_cast<GLsizeiptr>(i.size_bytes()), i.data(), gl_stream_draw);
        for (const DrawCmd &cmd : list->commands()) {
            Scissor s = scissor(cmd.clip, pixels, size.width, size.height);
            if (cmd.index_count == 0 || s.empty()) continue;
            GLuint name = white_;
            float coverage = 0.0f;
            if (cmd.texture.owner == TextureId::Owner::program) {
                name = static_cast<GLuint>(cmd.texture.value);
            } else if (cmd.texture.owner == TextureId::Owner::finlet) {
                auto it = textures_.find(cmd.texture.value);
                if (it == textures_.end()) continue;
                name = it->second.name;
                coverage = it->second.format == TextureFormat::a8 ? 1.0f : 0.0f;
            }
            gl.BindTexture(gl_texture_2d, name);
            gl.Uniform1f(coverage_at_, coverage);
            gl.Scissor(s.x, height - s.y - s.height, s.width, s.height);
            gl.DrawElements(gl_triangles, static_cast<GLsizei>(cmd.index_count), gl_unsigned_int,
                            reinterpret_cast<const void *>(std::size_t{cmd.index_offset} * sizeof(std::uint32_t)));
        }
    }
    gl.Disable(gl_scissor_test);
    gl.BindFramebuffer(gl_read_framebuffer, t.framebuffer);
    gl.BindFramebuffer(gl_draw_framebuffer, 0);
    gl.BlitFramebuffer(0, 0, width, height, 0, 0, width, height, gl_color_buffer_bit, gl_nearest);
}

/* The graphics card was reset: nothing that the context has is there any more. */
void OpenGl::look_for_loss() {
    if (!reset_status_ || reset_status_() == 0) return;
    lost_ = true;
    // It tells the same until the card can be used again; a new renderer needs that.
    for (int i = 0; i < 200 && reset_status_() != 0; ++i) Sleep(10);
}

void OpenGl::render(const Frame &frame) {
    HDC dc = nullptr;
    if (lost_ || !use(0, dc)) return;
    for (const TextureRequest &r : frame.textures) apply(r);
    for (const DrawData &d : frame.windows) draw(d);
    // Of several windows only the last waits for the screen, or each would for a frame.
    std::size_t left = frame.windows.size();
    for (const DrawData &d : frame.windows) {
        --left;
        auto it = targets_.find(d.window);
        if (it == targets_.end() || !use(d.window, dc)) continue;
        if (swap_interval_) swap_interval_(options.vsync && left == 0 ? 1 : 0);
        SwapBuffers(dc);
    }
    look_for_loss();
}

bool OpenGl::capture(WindowId window, Vector<std::uint8_t> &pixels, std::uint32_t &width, std::uint32_t &height) {
    auto it = targets_.find(window);
    HDC dc = nullptr;
    if (lost_ || it == targets_.end() || it->second.width == 0 || !use(0, dc)) return false;
    const Target &t = it->second;
    width = t.width;
    height = t.height;
    auto w = static_cast<GLsizei>(width), h = static_cast<GLsizei>(height);
    GLuint framebuffer = 0, color = 0;
    gl.GenFramebuffers(1, &framebuffer);
    gl.GenRenderbuffers(1, &color);
    gl.BindRenderbuffer(gl_renderbuffer, color);
    gl.RenderbufferStorageMultisample(gl_renderbuffer, 0, gl_rgba8, w, h);
    gl.BindFramebuffer(gl_draw_framebuffer, framebuffer);
    gl.FramebufferRenderbuffer(gl_draw_framebuffer, gl_color_attachment0, gl_renderbuffer, color);
    gl.BindFramebuffer(gl_read_framebuffer, t.framebuffer);
    gl.Disable(gl_scissor_test);
    gl.BlitFramebuffer(0, 0, w, h, 0, 0, w, h, gl_color_buffer_bit, gl_nearest);
    gl.BindFramebuffer(gl_read_framebuffer, framebuffer);
    std::size_t row = std::size_t{width} * 4;
    Vector<std::uint8_t> up(row * height);
    gl.BindBuffer(gl_pixel_pack_buffer, 0);
    gl.PixelStorei(gl_pack_alignment, 1);
    gl.ReadPixels(0, 0, w, h, gl_rgba, gl_unsigned_byte, up.data());
    gl.BindFramebuffer(gl_framebuffer, 0);
    gl.DeleteFramebuffers(1, &framebuffer);
    gl.DeleteRenderbuffers(1, &color);
    pixels.resize(up.size());
    for (std::uint32_t y = 0; y < height; ++y) std::memcpy(pixels.data() + y * row, up.data() + (height - 1 - y) * row, row);
    return true;
}

}  // namespace

std::unique_ptr<WindowRenderer> make_opengl(WindowSystem &system, const RendererOptions &options) {
    auto r = std::make_unique<OpenGl>(system);
    r->options = options;
    if (!r->start()) return nullptr;
    return r;
}

}  // namespace finlet::render
