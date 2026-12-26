#include "finlet/app.hpp"
#include "finlet/theme.hpp"
#include "finlet/widget.hpp"

#include <algorithm>
#include <utility>

namespace finlet {

App::App() : system_(make_window_system()), ui_(std::make_unique<Ui>(system_.get())) {}
App::~App() { end(); }

void App::end() {
    if (system_) system_->set_frame(nullptr, nullptr);
    ui_->set_window_host(nullptr);
    renderer_.reset();
}

bool App::open(const WindowDesc &main, RendererKind renderer, AppDelegate *delegate) {
    if (!system_ || renderer_ || !system_->open(main)) return false;
    delegate_ = delegate;
    kind_ = renderer;
    renderer_ = make_renderer(*system_, renderer);
    if (!renderer_) return false;
    Fonts &fonts = ui_->fonts();
    if (fonts.default_font() == 0) {
        Vector<FontId> fallbacks;
        for (const SystemFont &f : system_ui_fonts())
            if (FontId id = fonts.add(f.file, f.face)) fallbacks.push_back(id);
        if (!fallbacks.empty()) fallbacks.erase(fallbacks.begin());    // (the first is the default)
        fonts.set_fallbacks(fallbacks);
        fonts.set_glyph_source(system_glyphs());
    }
    ui_->set_font_loader([&fonts](std::string_view name) {
        const bool bold = name.starts_with("bold"), italic = name.ends_with("italic");
        std::optional<SystemFont> f;
        if (name == "monospace") f = system_monospace_font();
        else if (name == "bold" || name == "italic" || name == "bold italic") f = system_styled_font(bold, italic);
        return f ? fonts.add(f->file, f->face) : 0;
    });
    add_window(0, 0);
    ui_->set_window_host(this);
    ui_->set_motion(!system_->reduced_motion());
    use_theme(default_theme(ui_->tree().styles()));
    system_->set_frame(
        [](void *user) {
            auto *app = static_cast<App *>(user);
            app->handle_events();
            app->draw();
        },
        this);
    animating_ = true;
    return true;
}

void App::add_window(WindowId window, WindowId parent) {
    windows_.push_back({window, parent});
    ui_->set_window(window, as<Vec2>(system_->window_size(window)), system_->window_scale(window));
}

WindowId App::open_window(const WindowDesc &desc) {
    if (!is_open()) return 0;
    WindowId w = system_->create_window(desc);
    if (w != 0) add_window(w, desc.parent);
    animating_ = true;
    return w;
}

void App::close_window(WindowId window) {
    for (Open &w : windows_)
        if (w.id == window) w.closing = true;
    animating_ = true;
}

void App::use_theme(ThemeRef theme) {
    if (!is_open()) return;
    ui_->tree().set_default_theme(std::move(theme));
    auto &panel = make<Panel>(*ui_);
    set_background(panel.color("background"));
    panel.destroy();
}

void App::set_background(Color c) noexcept {
    if (!renderer_) return;
    const auto b = as<basic::Color>(c);
    const std::uint8_t from[] = {b.r, b.g, b.b, b.a};
    for (int i = 0; i < 4; ++i) renderer_->options.clear_color[i] = static_cast<float>(from[i]) / 255.0f;
}

void App::close_now(WindowId window) {
    auto it = std::find_if(windows_.begin(), windows_.end(), [window](const Open &w) { return w.id == window; });
    if (it == windows_.end()) return;
    if (window == 0) {
        ended_ = true;
        return;
    }
    windows_.erase(it);
    // Those that belong to it first.
    for (;;) {
        auto child = std::find_if(windows_.begin(), windows_.end(),
                                  [window](const Open &w) { return w.id != 0 && w.parent == window; });
        if (child == windows_.end()) break;
        close_now(child->id);
    }
    renderer_->forget_window(window);
    ui_->forget_window(window);
    system_->destroy_window(window);
    if (delegate_) delegate_->window_closed(window);
}

void App::handle_events() {
    for (Event e; !ended_ && system_->poll(e);) {
        if (e.type == EventType::window_close) {
            if (!delegate_ || !delegate_->close_requested(e.window)) close_window(e.window);
        } else if (!ui_->handle(e) && delegate_) {
            delegate_->event(e);
        }
        if (e.type == EventType::window_blur && delegate_) delegate_->window_left(e.window);
        animating_ = true;    // (something may move because of it)
    }
}

void App::draw() {
    if (ended_ || drawing_) return;
    drawing_ = true;
    if (delegate_) delegate_->frame(now());
    if (renderer_->lost()) {
        RendererOptions options = renderer_->options;
        renderer_.reset();
        renderer_ = make_renderer(*system_, kind_, options);
        ui_->forget_textures();
        if (!renderer_) ended_ = true;
    }
    if (renderer_) {
        for (const Open &w : windows_) ui_->set_window_shown(w.id, system_->window_shown(w.id));
        renderer_->render(ui_->frame(now()));
        if (ui_->animating()) animating_ = true;
        if (renderer_->lost()) animating_ = true;    // (the next frame makes another)
    }
    drawing_ = false;
}

bool App::step(double wait) {
    if (!is_open()) return false;
    if (drawing_) return !ended_;    // (from a draw)
    double until = wait;
    for (const std::optional<double> next : {ui_->router().next_update(), ui_->next_frame()}) {
        if (!next) continue;
        double left = std::max(0.0, *next - now());
        until = until < 0.0 ? left : std::min(until, left);
    }
    // (With every window hidden no frame waits for the screen: not faster than 60 a second.)
    bool shown = std::any_of(windows_.begin(), windows_.end(), [this](const Open &w) { return system_->window_shown(w.id); });
    if (std::exchange(animating_, false)) {
        if (!shown) system_->wait(1.0 / 60.0);
    } else if (!system_->wait(until)) {
        return true;
    }
    handle_events();
    // What an event changed is drawn now; one more frame only when somebody asks for it.
    animating_ = false;
    for (std::size_t i = 0; i < windows_.size();) {
        if (!windows_[i].closing) {
            ++i;
            continue;
        }
        close_now(windows_[i].id);
        if (ended_) break;
        i = 0;
    }
    if (!ended_) draw();
    if (ended_) end();
    return !ended_;
}

}  // namespace finlet
