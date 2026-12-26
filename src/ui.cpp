#include "finlet/ui.hpp"

#include <algorithm>
#include <utility>

namespace finlet {

bool is_link(std::string_view url) noexcept {
    for (std::string_view with : {"https://", "http://", "mailto:"})
        if (url.size() > with.size() && std::equal(with.begin(), with.end(), url.begin(), [](char a, char b) {
                return a == (b >= 'A' && b <= 'Z' ? static_cast<char>(b + 32) : b);
            }))
            return true;
    return false;
}

Ui::Ui(Platform *platform, StylesRef styles) : platform_(platform), tree_(std::move(styles)), router_(tree_) {}
Ui::~Ui() {
    // Widgets tell the Ui when they end: while all of it is there.
    ++busy_;
    while (Control *any = tree_.any()) {
        Control &top = any->root();
        if (!tree_.destroy(top)) break;
    }
    busy_ = 0;
    end_retired();
}

void Ui::end_retired() {
    // (One that ends may end others.)
    while (busy_ == 0 && !retired_.empty()) Vector<std::unique_ptr<ControlDelegate>>().swap(retired_);
}

namespace {
struct Busy {
    explicit Busy(int &n) noexcept : n(n) { ++n; }
    ~Busy() { --n; }
    Busy(const Busy &) = delete;
    Busy &operator=(const Busy &) = delete;
    int &n;
};
}  // namespace

Ui::Window *Ui::find(WindowId window) noexcept {
    for (const auto &w : windows_)
        if (w->id == window) return w.get();
    return nullptr;
}
const Ui::Window *Ui::find(WindowId window) const noexcept { return const_cast<Ui *>(this)->find(window); }

void Ui::set_window(WindowId window, Vec2 size, float scale) {
    Window *w = find(window);
    if (!w) {
        w = windows_.emplace_back(std::make_unique<Window>()).get();
        w->id = window;
        w->list = std::make_unique<DrawList>();
    }
    std::erase(leaving_, window);
    w->size = as<basic::Vec2>(size);
    w->scale = scale > 0.0f ? scale : 1.0f;
    router_.set_window_size(window, size);
}
void Ui::set_window_shown(WindowId window, bool shown) noexcept {
    if (Window *w = find(window)) w->shown = shown;
}
void Ui::forget_window(WindowId window) {
    if (framing_) {
        if (find(window) && std::find(leaving_.begin(), leaving_.end(), window) == leaving_.end())
            leaving_.push_back(window);
        return;
    }
    router_.forget_window(window);
    if (std::erase_if(windows_, [window](const auto &w) { return w->id == window; }) && popups_)
        popups_->window_closed(window);
}

WindowId Ui::open_window(const WindowDesc &desc) {
    if (host_) return host_->open_window(desc);
    if (!platform_) return 0;
    const WindowId window = platform_->create_window(desc);
    if (window != 0) set_window(window, vec2(desc.rect.w, desc.rect.h), window_scale(desc.parent));
    return window;
}
void Ui::close_window(WindowId window) {
    if (host_) {
        host_->close_window(window);
    } else if (has_window(window)) {
        forget_window(window);
        if (platform_) platform_->destroy_window(window);
    }
}

FontId Ui::font_family(std::string_view name) {
    if (const FontId known = fonts_.family(styles().find(name))) return known;
    if (!font_loader_ || std::find(missing_fonts_.begin(), missing_fonts_.end(), name) != missing_fonts_.end()) return 0;
    const FontId font = font_loader_(name);
    if (font) fonts_.set_family(styles().name(name), font);
    else missing_fonts_.emplace_back(name);
    return font;
}

std::uint64_t Ui::after(double seconds, std::function<void()> what) {
    timers_.push_back({++last_timer_, seconds, std::nullopt, std::move(what)});
    return last_timer_;
}
void Ui::cancel_after(std::uint64_t timer) noexcept {
    std::erase_if(timers_, [timer](const Timer &t) { return t.id == timer; });
}
std::optional<double> Ui::next_frame() const noexcept {
    std::optional<double> next = due_;
    for (const Timer &t : timers_) {
        const double due = t.due.value_or(0.0);
        if (!next || due < *next) next = due;
    }
    return next;
}
void Ui::start_timers() noexcept {
    for (Timer &t : timers_)
        if (!t.due) t.due = now_ + t.wait;
}
void Ui::run_timers() {
    start_timers();
    // (By id: one may add and cancel others.)
    Vector<std::uint64_t> due;
    for (const Timer &t : timers_)
        if (*t.due <= now_) due.push_back(t.id);
    for (std::uint64_t id : due) {
        const auto at = std::find_if(timers_.begin(), timers_.end(), [id](const Timer &t) { return t.id == id; });
        if (at == timers_.end()) continue;
        const std::function<void()> what = std::move(at->what);
        timers_.erase(at);
        if (what) what();
    }
}
Vec2 Ui::window_size(WindowId window) const noexcept {
    const Window *w = find(window);
    return w ? as<Vec2>(w->size) : vec2(0.0f, 0.0f);
}
float Ui::window_scale(WindowId window) const noexcept {
    const Window *w = find(window);
    return w ? w->scale : 1.0f;
}

bool Ui::handle(const Event &event) {
    end_retired();
    Busy busy(busy_);
    switch (event.type) {
    case EventType::window_resize:
        if (Window *w = find(event.window)) w->size = event.size;
        break;
    case EventType::window_scale:
        if (Window *w = find(event.window); w && event.scale > 0.0f) w->scale = event.scale;
        break;
    case EventType::window_minimize: set_window_shown(event.window, false); break;
    case EventType::window_restore: set_window_shown(event.window, true); break;
    case EventType::clipboard_text: {
        // It answers `paste`: for the control that asked, if it still has the focus.
        Control *c = tree_.get(std::exchange(pasting_, ControlId{}));
        if (!c || router_.focused(event.window) != c || event.text.empty()) return false;
        Event typed = event;
        typed.type = EventType::text;
        return router_.handle(typed);
    }
    case EventType::clipboard_image: image_ = event.text; return true;
    default: break;
    }
    const bool taken = router_.handle(event);
    if (event.type == EventType::window_blur && popups_) popups_->window_left(event.window);
    return taken;
}

const Frame &Ui::frame(double now) {
    if (framing_) return frame_;    // (from a draw)
    end_retired();
    Busy busy(busy_);
    now_ = now;
    animating_ = false;
    due_.reset();
    if (answer_) handle(*std::exchange(answer_, std::nullopt));
    run_timers();
    tree_.begin_frame(now);
    run_animations();
    if (popups_) popups_->frame();
    start_timers();
    router_.update(now);
    fonts_.begin_frame();
    frame_.textures.clear();
    frame_.windows.clear();
    framing_ = true;
    for (std::size_t i = 0; i < windows_.size(); ++i) {
        Window &w = *windows_[i];
        if (platform_) tell_platform(w);
        if (!w.shown) continue;
        w.list->clear();
        w.list->set_feather(w.scale > 0.0f ? 1.0f / w.scale : 0.0f);
        Painter painter(*w.list, fonts_, w.scale);
        for (Control *root : router_.roots(w.id)) paint(*root, painter);
        DrawData &d = frame_.windows.emplace_back();
        d.window = w.id;
        d.size = w.size;
        d.scale = w.scale;
        d.lists.push_back(w.list.get());
    }
    framing_ = false;
    if (tree_.moving()) animate();
    for (WindowId id : std::exchange(leaving_, {})) {
        std::erase_if(frame_.windows, [id](const DrawData &d) { return d.window == id; });
        forget_window(id);
    }
    textures_->collect(frame_.textures);
    fonts_.end_frame(frame_.textures);
    return frame_;
}

void Ui::forget_textures() noexcept {
    textures_->forget_textures();
    fonts_.forget_textures();
}

void Ui::tell_platform(Window &w) {
    // The shape of the control that holds the mouse, or the one under it.
    Control *under = router_.holder(0, PointerButton::left);
    if (!under) under = router_.hovered();
    Cursor cursor = Cursor::arrow;
    if (under && router_.window_of(*under) == w.id) {
        for (const Control *c = under; c; c = c->parent())
            if (c->cursor() && !c->disabled()) {
                cursor = *c->cursor();
                break;
            }
    }
    if (cursor != w.cursor) {
        w.cursor = cursor;
        platform_->set_cursor(w.id, cursor);
    }

    // An end is told even when another control, or the same, goes on: what an input method was
    // composing is not carried over.
    if (std::exchange(w.stop_typing, false) && w.typing) {
        w.typing = false;
        platform_->stop_text_input(w.id);
    }
    Control *typed = input_.control.none() ? nullptr : tree_.get(input_.control);
    if (typed && router_.focused(w.id) == typed) {
        const Transform t = typed->transform();
        const basic::Rect c{t.x + input_.caret.x * t.scale, t.y + input_.caret.y * t.scale, input_.caret.w * t.scale,
                            input_.caret.h * t.scale};
        if (!w.typing || w.kind != input_.kind || !equal(w.caret, c)) {
            platform_->start_text_input(w.id, input_.kind, c);
            w.typing = true;
            w.kind = input_.kind;
            w.caret = c;
        }
    } else if (w.typing) {
        w.typing = false;
        platform_->stop_text_input(w.id);
    }
}

void Ui::set_text_input(Control &control, TextInputKind kind, Rect caret) {
    input_ = {control.id(), kind, as<basic::Rect>(caret)};
}
void Ui::stop_text_input(Control &control) noexcept {
    if (input_.control != control.id()) return;
    input_ = {};
    for (const auto &w : windows_)
        if (router_.window_of(control) == w->id) w->stop_typing = true;
}

bool Ui::paste(Control &control) {
    for (const auto &w : windows_) {
        const WindowId id = w->id;
        if (router_.focused(id) != &control) continue;
        pasting_ = control.id();
        if (platform_) {
            platform_->request_clipboard_text(id);
        } else {
            Event e;
            e.type = EventType::clipboard_text;
            e.window = id;
            e.text = clipboard_;
            answer_ = std::move(e);
        }
        return true;
    }
    return false;
}
void Ui::copy(std::string_view text) {
    if (platform_) platform_->set_clipboard_text(text);
    else {
        clipboard_ = text;
        clipboard_image_.clear();
    }
}

namespace {

/* A BMP file: rows from the bottom, blue first, each padded to 4 bytes; on white. */
std::string bmp_of(const Bitmap &b) {
    constexpr std::uint32_t head = 14 + 40;
    const std::uint32_t row = (b.width() * 3 + 3) / 4 * 4;
    std::string out(head + static_cast<std::size_t>(row) * b.height(), '\0');
    const auto put = [&out](std::size_t at, std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out[at + static_cast<std::size_t>(i)] = static_cast<char>(v >> 8 * i & 255u);
    };
    out[0] = 'B';
    out[1] = 'M';
    put(2, static_cast<std::uint32_t>(out.size()), 4);
    put(10, head, 4);
    put(14, 40, 4);
    put(18, b.width(), 4);
    put(22, b.height(), 4);
    put(26, 1, 2);
    put(28, 24, 2);
    put(34, row * b.height(), 4);
    const std::uint8_t *from = b.pixels().data();
    for (std::uint32_t y = 0; y < b.height(); ++y) {
        char *to = out.data() + head + static_cast<std::size_t>(row) * (b.height() - 1 - y);
        for (std::uint32_t x = 0; x < b.width(); ++x, from += 4, to += 3)
            for (int i = 0; i < 3; ++i) to[2 - i] = static_cast<char>(from[i] + (255 - from[3]));    // (premultiplied)
    }
    return out;
}

}  // namespace

bool Ui::copy_image(const Bitmap &bitmap) {
    const Vector<std::uint8_t> png = bitmap.encode_png();
    if (png.empty()) return false;
    const std::string_view file(reinterpret_cast<const char *>(png.data()), png.size());
    if (platform_) {
        const std::string bmp = bmp_of(bitmap);
        return platform_->set_clipboard_image({file, bmp});
    }
    clipboard_image_ = file;
    clipboard_.clear();
    return true;
}

void Ui::ask_image(WindowId window) {
    image_.reset();
    if (!platform_) image_ = clipboard_image_;
    else if (!platform_->request_clipboard_image(window) && !image_) image_ = std::string();
}

}  // namespace finlet
