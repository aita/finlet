#include "finlet/renderers.hpp"

#include "renderer_common.hpp"

namespace finlet {

std::unique_ptr<WindowRenderer> make_renderer([[maybe_unused]] WindowSystem &system, RendererKind kind,
                                              [[maybe_unused]] const RendererOptions &options) {
    auto make = [&](RendererKind k) -> std::unique_ptr<WindowRenderer> {
        switch (k) {
#if defined(FINLET_HAS_DIRECT3D11)
        case RendererKind::direct3d11: return render::make_direct3d11(system, options);
#endif
#if defined(FINLET_HAS_OPENGL)
        case RendererKind::opengl: return render::make_opengl(system, options);
#endif
#if defined(FINLET_HAS_VULKAN)
        case RendererKind::vulkan: return render::make_vulkan(system, options);
#endif
        default: return nullptr;
        }
    };
    if (kind != RendererKind::automatic) return make(kind);
    for (RendererKind k : {RendererKind::direct3d11, RendererKind::opengl, RendererKind::vulkan})
        if (auto r = make(k)) return r;
    return nullptr;
}

}  // namespace finlet
