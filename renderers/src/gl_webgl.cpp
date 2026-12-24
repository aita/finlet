// WebGL 2 on the page's canvas. Its functions are OpenGL ES 3's, under OpenGL's names.
#include <GLES3/gl3.h>
#include <emscripten/html5_webgl.h>

#include <cstring>

#include "gl_context.hpp"

namespace finlet {
bool web_context_restored();    // window/src/web.cpp
}

namespace finlet::render {

namespace {

// What opengl.cpp uses. (Named here, so that nothing else of OpenGL ES comes into the program.)
#define FINLET_GL_NAMES(X) \
    X(ActiveTexture) X(AttachShader) X(BindBuffer) X(BindFramebuffer) X(BindRenderbuffer) X(BindSampler) \
    X(BindTexture) X(BlendEquation) X(ColorMask) X(BindVertexArray) X(BlendFunc) X(BlitFramebuffer) X(BufferData) \
    X(CheckFramebufferStatus) X(Clear) X(ClearColor) X(CompileShader) X(CreateProgram) X(CreateShader) \
    X(DeleteBuffers) X(DeleteFramebuffers) X(DeleteProgram) X(DeleteRenderbuffers) X(DeleteShader) X(DeleteTextures) \
    X(DeleteVertexArrays) X(Disable) X(DrawElements) X(Enable) X(EnableVertexAttribArray) X(FramebufferRenderbuffer) \
    X(GenBuffers) X(GenFramebuffers) X(GenRenderbuffers) X(GenTextures) X(GenVertexArrays) X(GetIntegerv) \
    X(GetProgramiv) X(GetShaderiv) X(GetString) X(GetUniformLocation) X(LinkProgram) X(PixelStorei) X(ReadPixels) \
    X(RenderbufferStorageMultisample) X(Scissor) X(ShaderSource) X(TexImage2D) X(TexParameteri) X(TexSubImage2D) \
    X(Uniform1f) X(Uniform2f) X(UseProgram) X(VertexAttribPointer) X(Viewport)

struct Named {
    const char *name;
    void *function;
};
const Named functions[] = {
#define X(name) {"gl" #name, reinterpret_cast<void *>(&::gl##name)},
    FINLET_GL_NAMES(X)
#undef X
};

/* As glGetGraphicsResetStatus: a renderer whose context was lost is made again once the browser
   gives the graphics back. (Until then drawing does nothing.) */
unsigned reset_status() { return web_context_restored() ? 1u : 0u; }

class WebGl final : public GlContext {
public:
    explicit WebGl(EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context) : context_(context) {}
    ~WebGl() override { emscripten_webgl_destroy_context(context_); }
    bool use(WindowId) override { return emscripten_webgl_make_context_current(context_) == EMSCRIPTEN_RESULT_SUCCESS; }
    void show(bool) override {}    // (when the frame's function returns)
    void *find(const char *name) override {
        if (std::strcmp(name, "glGetGraphicsResetStatus") == 0) return reinterpret_cast<void *>(&reset_status);
        for (const Named &f : functions)
            if (std::strcmp(name, f.name) == 0) return f.function;
        return nullptr;
    }
    bool tells_reset() const noexcept override { return true; }

private:
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_;
};

}  // namespace

std::unique_ptr<GlContext> make_gl_context(WindowSystem &system) {
    if (system.native(0).kind != NativeWindow::Kind::canvas) return nullptr;
    EmscriptenWebGLContextAttributes a;
    emscripten_webgl_init_context_attributes(&a);
    a.majorVersion = 2;
    a.alpha = true;                // the same format as what is resolved into it
    a.premultipliedAlpha = true;
    a.depth = a.stencil = false;
    a.antialias = false;           // (the renderer has its own samples)
    a.preserveDrawingBuffer = true;    // a frame is drawn only when something changed
    const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE c = emscripten_webgl_create_context("#canvas", &a);
    if (c <= 0) return nullptr;
    auto context = std::make_unique<WebGl>(c);
    if (!context->use(0)) return nullptr;
    return context;
}

}  // namespace finlet::render
