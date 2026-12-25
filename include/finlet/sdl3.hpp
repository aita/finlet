/*
 * Finlet's SDL3 backend: a Platform on SDL3's video and events, and a Renderer
 * on SDL3's 2D renderer (SDL_Renderer). Optional: built with FINLET_SDL3=ON,
 * and nothing else in Finlet uses SDL.
 *
 * Use:
 *     SDL_Window *main = SDL_CreateWindow("app", 800, 600,
 *                                         SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
 *     finlet::sdl3::Platform platform(main);         // main is window 0
 *     finlet::sdl3::Renderer renderer(platform);     // makes or adopts each window's SDL_Renderer
 *     loop:
 *         SDL_Event e; finlet::Vector<finlet::Event> events;
 *         while (SDL_PollEvent(&e)) platform.translate(e, events);
 *         platform.take_pending(events);             // answers such as the clipboard's text
 *         ... give the events to Finlet, build the Frame ...
 *         renderer.render(frame);                    // clears and presents each window by default
 *
 * Coordinates: a window's scale is SDL_GetWindowDisplayScale, so a logical pixel
 * looks the same size on every system. SDL's own window coordinates are logical
 * pixels on macOS and Wayland but framebuffer pixels on Windows and X11 (a 800 x 600
 * window at 150 % is 533 x 400 logical pixels there): this platform converts, in both
 * directions. PlatformOptions::scale fixes the scale instead. Make windows with
 * SDL_WINDOW_HIGH_PIXEL_DENSITY; the windows this platform makes have it.
 */
#ifndef FINLET_SDL3_HPP
#define FINLET_SDL3_HPP

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

#include "finlet/backend.hpp"
#include "finlet/input.hpp"
#include "finlet/memory.hpp"

namespace finlet::sdl3 {

class Renderer;

struct PlatformOptions {
    /* Framebuffer pixels per logical pixel, in every window; 0: each display's own. */
    float scale = 0.0f;
};

class Platform final : public finlet::Platform {
public:
    /* `main` stays the program's: it becomes window 0 and is never destroyed here. */
    explicit Platform(SDL_Window *main, PlatformOptions options = {});
    ~Platform() override;
    Platform(const Platform &) = delete;
    Platform &operator=(const Platform &) = delete;

    /* Appends the Finlet events of one SDL event (none for events of other
       windows, and for those Finlet does not use). The mouse events SDL makes
       up from touches and pens are dropped: fingers and pens come as their own
       pointers. */
    void translate(const SDL_Event &event, Vector<Event> &out);
    /* Appends the events the platform made itself (clipboard_text answers). */
    void take_pending(Vector<Event> &out);

    /* The SDL window of a Finlet window, or null. */
    SDL_Window *window(WindowId id) const noexcept;
    /* The Finlet window of an SDL window, or false when it is not one of ours. */
    bool window_id(SDL_WindowID sdl, WindowId &out) const noexcept;
    /* A window's size in logical pixels and its scale, for DrawData. */
    basic::Vec2 window_size(WindowId id) const noexcept;
    float window_scale(WindowId id) const noexcept;

    // finlet::Platform
    PlatformCapabilities capabilities() const override;
    void request_clipboard_text(WindowId window) override;
    void set_clipboard_text(std::string_view text) override;
    bool request_clipboard_image(WindowId window) override;
    bool set_clipboard_image(const ClipboardImage &image) override;
    void set_cursor(WindowId window, Cursor cursor) override;
    void start_text_input(WindowId window, TextInputKind kind, basic::Rect caret) override;
    void stop_text_input(WindowId window) override;
    basic::Rect work_area(WindowId window) override;
    bool map_point(WindowId from, WindowId to, basic::Vec2 &at) override;
    WindowId create_window(const WindowDesc &desc) override;
    void destroy_window(WindowId window) override;
    void set_window_rect(WindowId window, basic::Rect rect) override;
    void set_window_title(WindowId window, std::string_view title) override;
    void focus_window(WindowId window) override;
    bool open_url(std::string_view url) override;
    void wake() override;

private:
    friend class Renderer;

    struct Win {
        SDL_Window *sdl = nullptr;
        WindowId parent = 0;
        bool popup = false;
        float scale = 1.0f;   // framebuffer pixels per logical pixel
        float unit = 1.0f;    // SDL window coordinates per logical pixel
        bool text_input = false;
        TextInputKind text_kind = TextInputKind::text;
        Cursor cursor = Cursor::arrow;
    };

    Win *find(WindowId id) noexcept;
    const Win *find(WindowId id) const noexcept;
    /* Reads the window's scale again; true when it (or the unit) changed. */
    bool update_scale(Win &w) const noexcept;
    float unit(WindowId id) const noexcept;
    void show_cursor(Cursor cursor);
    std::uint64_t pointer_id(PointerKind kind, std::uint64_t raw);
    void release_pointer(PointerKind kind, std::uint64_t raw);

    PlatformOptions options_;
    std::unordered_map<WindowId, Win> windows_;
    std::unordered_map<SDL_WindowID, WindowId> by_sdl_;
    WindowId next_window_ = 1;
    std::unordered_map<std::uint64_t, std::uint64_t> pointers_[3];   // by PointerKind: SDL id -> Finlet id
    std::unordered_map<std::uint64_t, float> pen_pressure_;
    std::uint64_t next_pointer_ = 1;
    SDL_Cursor *cursors_[13] = {};
    bool cursor_hidden_ = false;
    std::uint32_t wake_event_ = 0;
    std::string files_;       // dropped so far, a line each
    Vector<Event> pending_;
    Renderer *renderer_ = nullptr;
};

struct RendererOptions {
    /* Clear each window before drawing it, to this colour (straight alpha, 0..1). */
    bool clear = true;
    float clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    /* Present each window after drawing it. A program that draws its own content
       with the same SDL_Renderer first sets clear and present to false and
       presents itself. */
    bool present = true;
};

/*
 * Draws Frames with SDL_Renderer. Each window has its own SDL_Renderer: the
 * window's existing one (SDL_GetRenderer) if the program made one, else one made
 * here (and destroyed with the window or this Renderer). Finlet's textures are
 * kept in memory and uploaded to each window's renderer as it first needs them.
 *
 * A program's texture (TextureId::program_texture) carries an SDL_Texture * of
 * that window's renderer, premultiplied; it is drawn with
 * SDL_BLENDMODE_BLEND_PREMULTIPLIED, which is set on it. SDL's software renderer
 * cannot blend premultiplied triangles: there Finlet's colours and textures are
 * turned back to straight alpha and drawn with SDL_BLENDMODE_BLEND (the same
 * colours, a little less exact at low alpha), and a program's texture must be
 * straight alpha.
 */
class Renderer final : public finlet::Renderer {
public:
    explicit Renderer(Platform &platform, RendererOptions options = {});
    ~Renderer() override;
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    void render(const Frame &frame) override;

    /* A window's SDL_Renderer (made if it has none yet), for the program's own
       textures and drawing; null if the window is unknown or it could not be made. */
    SDL_Renderer *renderer(WindowId window);
    RendererOptions &options() noexcept { return options_; }

private:
    friend class Platform;

    struct Texture {
        TextureFormat format = TextureFormat::rgba8;
        TextureFilter filter = TextureFilter::linear;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        Vector<std::uint8_t> rgba;   // premultiplied RGBA8, width * height * 4
        std::uint64_t version = 0;
    };
    struct Uploaded {
        SDL_Texture *texture = nullptr;
        std::uint64_t version = 0;
    };
    struct Target {
        SDL_Renderer *renderer = nullptr;
        bool owned = false;
        bool straight = false;   // the software renderer: straight alpha (see renderer())
        std::unordered_map<std::uint64_t, Uploaded> textures;   // Finlet texture value -> upload
    };

    void apply(const TextureRequest &request);
    SDL_Texture *texture_for(Target &target, TextureId id);
    void draw_window(const DrawData &data);
    void forget_window(WindowId window);
    void forget_uploads(WindowId window);
    void release(Target &target);

    Platform &platform_;
    RendererOptions options_;
    std::unordered_map<std::uint64_t, Texture> textures_;
    std::unordered_map<WindowId, Target> targets_;
    Vector<float> xy_;
    Vector<SDL_FColor> colors_;
    Vector<std::uint8_t> straight_;
};

/* The Finlet key of an SDL scancode (Key::unknown for others). */
Key key_from_scancode(SDL_Scancode scancode) noexcept;

}  // namespace finlet::sdl3

#endif
