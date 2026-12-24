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
    std::erase_if(windows_, [window](const auto &w) { return w->id == window; });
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
    default: break;
    }
    return router_.handle(event);
}

const Frame &Ui::frame(double now) {
    if (framing_) return frame_;    // (from a draw)
    if (answer_) handle(*std::exchange(answer_, std::nullopt));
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
    for (WindowId id : std::exchange(leaving_, {})) {
        std::erase_if(frame_.windows, [id](const DrawData &d) { return d.window == id; });
        forget_window(id);
    }
    textures_.collect(frame_.textures);
    fonts_.end_frame(frame_.textures);
    return frame_;
}

void Ui::forget_textures() noexcept {
    textures_.forget_textures();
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
    else clipboard_ = text;
}

}  // namespace finlet
