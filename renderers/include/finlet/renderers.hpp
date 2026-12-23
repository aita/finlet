/*
 * Finlet's renderers on graphics APIs, for the windows of its windowing library:
 *
 * - OpenGL 3.3;
 * - Direct3D 11, on Windows;
 * - Vulkan 1.0, where a driver has it.
 *
 * Each draws a Frame as draw.hpp says: every window of it is cleared, drawn and shown.
 * Edges are smoothed with 4 samples a pixel.
 *
 * TextureId::program_texture carries, for OpenGL, a texture's name; for Direct3D 11, an
 * ID3D11ShaderResourceView *; for Vulkan, a VkImageView (its image in the layout
 * SHADER_READ_ONLY_OPTIMAL). `native_device` gives what a program needs to make one.
 */
#ifndef FINLET_RENDERERS_HPP
#define FINLET_RENDERERS_HPP

#include <cstdint>
#include <memory>

#include "finlet/backend.hpp"
#include "finlet/memory.hpp"
#include "finlet/types.hpp"
#include "finlet/window.hpp"

namespace finlet {

enum class RendererKind : std::uint8_t {
    automatic,    // the first of the others that works: Direct3D 11, OpenGL, Vulkan
    opengl,
    direct3d11,
    vulkan,
};

struct RendererOptions {
    /* What a window is cleared to (straight alpha, 0..1). */
    float clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    /* Wait for the screen, so that a frame shows whole and the loop runs no faster. */
    bool vsync = true;
};

class WindowRenderer : public Renderer {
public:
    virtual RendererKind kind() const noexcept = 0;
    /* The graphics card's name, or "". */
    virtual const char *device_name() const noexcept = 0;
    /* Before a window is destroyed: gives up what it holds of it. */
    virtual void forget_window(WindowId window) = 0;
    /* The graphics card was lost (its driver was updated, it was taken away): make a new
       renderer, and every texture again (Fonts::forget_textures). */
    virtual bool lost() const noexcept = 0;
    /* The window as last drawn: premultiplied RGBA8, top row first. False when it was not. */
    virtual bool capture(WindowId window, Vector<std::uint8_t> &pixels, std::uint32_t &width,
                         std::uint32_t &height) = 0;
    /* Direct3D 11: the ID3D11Device. Vulkan: the VkDevice. OpenGL: null (its context is
       current while and after `render`). */
    virtual void *native_device() const noexcept = 0;

    RendererOptions options;
};

/* A renderer for the windows of a system, which must outlive it, or null when that kind does
   not work here. The main window must be open. */
std::unique_ptr<WindowRenderer> make_renderer(WindowSystem &system, RendererKind kind = RendererKind::automatic,
                                              const RendererOptions &options = {});

}  // namespace finlet

#endif
