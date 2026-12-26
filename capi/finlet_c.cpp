#include "finlet.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "embed.hpp"
#include "finlet/choices.hpp"
#include "finlet/fields.hpp"
#include "finlet/form.hpp"
#include "finlet/inspect.hpp"
#include "finlet/lists.hpp"
#include "finlet/panes.hpp"
#include "finlet/popups.hpp"
#include "finlet/rich.hpp"
#include "finlet/scroll.hpp"
#include "finlet/theme.hpp"
#include "finlet/ui.hpp"
#include "finlet/widgets.hpp"
#if defined(FINLET_C_APP)
#include "finlet/app.hpp"
#endif

using namespace finlet;

namespace {

using Id = long long;

Id number(ControlId id) noexcept { return static_cast<Id>(std::uint64_t{id.generation} << 32 | id.index); }
ControlId id_of(Id n) noexcept {
    auto u = static_cast<std::uint64_t>(n);
    return {static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(u >> 32)};
}
std::string_view view(const char *s) noexcept { return s ? std::string_view(s) : std::string_view(); }
Color color_of(unsigned int rgba) noexcept { return color_hex(rgba); }
unsigned int number(Color c) noexcept {
    auto b = as<basic::Color>(c);
    return static_cast<unsigned int>(b.r) << 24 | static_cast<unsigned int>(b.g) << 16 |
           static_cast<unsigned int>(b.b) << 8 | b.a;
}
fin_vec2 pair(Vec2 v) noexcept {
    auto b = as<basic::Vec2>(v);
    return {b.x, b.y};
}
fin_four four(Rect r) noexcept {
    auto b = as<basic::Rect>(r);
    return {b.x, b.y, b.w, b.h};
}
fin_four four(Edges e) noexcept {
    return {static_cast<float>(e.left), static_cast<float>(e.top), static_cast<float>(e.right), static_cast<float>(e.bottom)};
}
StyleName name_of(int n) noexcept { return {static_cast<std::uint32_t>(n)}; }

struct Callbacks {
    int (*event)(Id, Id, const fin_event *) = nullptr;
    fin_vec2 (*measure)(Id, Id, float) = nullptr;
    void (*arrange)(Id, Id, float, float, float, float) = nullptr;
    void (*draw)(Id, Id, float, float, int) = nullptr;
    int (*has_point)(Id, Id, float, float) = nullptr;
    void (*destroyed)(Id, Id) = nullptr;
    int (*shortcut)(Id, Id, int) = nullptr;
    int (*app)(int, int) = nullptr;
};
void (*told)(Id, Id, int, double, double, const char *) = nullptr;
Callbacks calls;
int callbacks_running = 0;
void (*moved)(long long, double, int) = nullptr;
struct Inside {
    Inside() noexcept { ++callbacks_running; }
    ~Inside() { --callbacks_running; }
    Inside(const Inside &) = delete;
    Inside &operator=(const Inside &) = delete;
};
/* Whether the scripts are still to be called: not once fin_end was called in a callback. */
bool listening() noexcept;
int call_app(int what, int window) {
    if (!calls.app || !listening()) return 0;
    Inside in;
    return calls.app(what, window);
}
// The numbers of the C names are the C++ ones.
static_assert(FIN_COMPOSITION == static_cast<int>(ControlEventKind::composition));
static_assert(FIN_FILES_DROP == static_cast<int>(ControlEventKind::files_drop));
static_assert(FIN_DRAG_END == static_cast<int>(ControlEventKind::drag_end));
static_assert(FIN_DISMISS == static_cast<int>(ControlEventKind::dismiss));
static_assert(FIN_BUBBLE == static_cast<int>(Phase::bubble));
static_assert(FIN_LAYOUT_CUSTOM == static_cast<int>(LayoutKind::custom));
static_assert(FIN_STYLE_FONT == static_cast<int>(StyleKind::font));
static_assert(FIN_BLEND_REPLACE == static_cast<int>(BlendMode::replace));
Painter *painter = nullptr;    // while a control draws

fin_event event_of(const ControlEvent &e, std::string &text) {
    fin_event o{};
    o.kind = static_cast<int>(e.kind);
    o.phase = static_cast<int>(e.phase);
    o.window = static_cast<int>(e.window);
    o.pointer_kind = static_cast<int>(e.pointer_kind);
    o.button = static_cast<int>(e.button);
    o.clicks = static_cast<int>(e.clicks);
    o.mods = e.mods;
    o.key = static_cast<int>(e.key);
    o.codepoint = static_cast<int>(e.codepoint);
    o.repeat = e.repeat;
    o.precise = e.precise;
    o.accepted = e.accepted;
    o.cursor = e.cursor;
    o.selection = e.selection_length;
    auto p = as<basic::Vec2>(e.pos), s = as<basic::Vec2>(e.start), d = as<basic::Vec2>(e.delta);
    o.x = p.x;
    o.y = p.y;
    o.start_x = s.x;
    o.start_y = s.y;
    o.delta_x = d.x;
    o.delta_y = d.y;
    o.pressure = e.pressure;
    o.time = e.time;
    o.pointer = static_cast<Id>(e.pointer);
    o.target = number(e.target);
    o.source = number(e.source);
    o.payload = static_cast<Id>(e.payload);
    text = e.text;
    o.text = text.c_str();
    return o;
}

/* The delegate of the controls with the same FIN_CALL_ flags. */
class Bridge final : public ScrollDelegate {
public:
    explicit Bridge(int flags) noexcept : flags_(flags) {}

    Vec2 content_size(Control &c, std::optional<float> width) override {
        if (!has(FIN_CALL_MEASURE) || !calls.measure || !listening()) return vec2(0.0f, 0.0f);
        Inside in;
        fin_vec2 v = calls.measure(number(c.id()), user(c), width.value_or(-1.0f));
        return vec2(v.x, v.y);
    }
    bool height_depends_on_width(Control &) override { return has(FIN_CALL_WRAPS); }
    void arrange(Control &c, Rect r) override {
        auto b = as<basic::Rect>(r);
        if (!has(FIN_CALL_ARRANGE) || !calls.arrange || !listening()) return;
        Inside in;
        calls.arrange(number(c.id()), user(c), b.x, b.y, b.w, b.h);
    }
    bool has_point(Control &c, Vec2 p) override {
        auto b = as<basic::Vec2>(p);
        if (!has(FIN_CALL_HAS_POINT) || !calls.has_point || !listening()) return ControlDelegate::has_point(c, p);
        Inside in;
        return calls.has_point(number(c.id()), user(c), b.x, b.y) != 0;
    }
    bool event(Control &c, const ControlEvent &e) override {
        if (has(FIN_CALL_EVENT) && calls.event && listening() && (e.phase != Phase::capture || has(FIN_CALL_CAPTURE))) {
            Inside in;
            std::string text;
            ControlId id = c.id();
            Tree &tree = c.tree();
            fin_event o = event_of(e, text);
            if (calls.event(number(id), user(c), &o)) return true;
            if (!tree.get(id)) return true;    // it destroyed the control
        }
        return c.kind() == LayoutKind::scroll && ScrollDelegate::event(c, e);
    }
    void draw(Control &c, Painter &p) override {
        if (!has(FIN_CALL_DRAW) || !call_draw(c, p, 0)) ControlDelegate::draw(c, p);
    }
    void draw_over(Control &c, Painter &p) override {
        if (c.kind() == LayoutKind::scroll) ScrollDelegate::draw_over(c, p);
        if (has(FIN_CALL_DRAW_OVER)) call_draw(c, p, 1);
    }
    void destroyed(Control &c) override {
        ScrollDelegate::destroyed(c);
        forget(number(c.id()));
        if (!calls.destroyed) return;
        Inside in;
        calls.destroyed(number(c.id()), user(c));
    }

private:
    static void forget(Id control);
    bool has(int flag) const noexcept { return (flags_ & flag) != 0; }
    static Id user(const Control &c) noexcept { return static_cast<Id>(c.user()); }
    bool call_draw(Control &c, Painter &p, int over) {
        if (!calls.draw || !listening()) return false;
        Inside in;
        Painter *before = std::exchange(painter, &p);
        auto r = as<basic::Rect>(c.rect());
        calls.draw(number(c.id()), user(c), r.w, r.h, over);
        painter = before;
        return true;
    }
    int flags_;
};

class ProgramRows;
class TreeScript;
/* A widget whose program answers some of the calls, and hears what it tells. */
class Script {
public:
    Script(const Script &) = delete;
    Script &operator=(const Script &) = delete;
    virtual bool own_event(const ControlEvent &e) = 0;
    virtual Vec2 own_measure(std::optional<float> width) = 0;
    virtual void own_draw(Painter &p) = 0;
    virtual ProgramRows *rows_part() noexcept = 0;    // null: it is no list
    virtual TreeScript *tree_part() noexcept = 0;
    void set_flags(int flags) noexcept { flags_ = flags; }
    void picked(int row) const { tell(FIN_TOLD_PICK, row); }
    void moved_row(int from, int to) const { tell(FIN_TOLD_MOVE, from, to); }
    void opens(int which) const { tell(FIN_TOLD_OPEN, which); }
    void closes() const { tell(FIN_TOLD_CLOSED); }
    void followed(const std::string &link) const { tell(FIN_TOLD_LINK, 0.0, 0.0, link.c_str()); }

protected:
    Script(Id id, int flags, Id user) noexcept : id_(id), user_(user), flags_(flags) {}
    ~Script() = default;
    bool has(int flag) const noexcept { return (flags_ & flag) != 0 && listening(); }
    void tell(int what, double a = 0.0, double b = 0.0, const char *text = "") const {
        if (!told || !listening()) return;
        Inside in;
        told(id_, user_, what, a, b, text);
    }
    const Id id_, user_;

private:
    int flags_;
};
/* The event that a script is told of now, for `fin_own_event`. */
struct Telling {
    Id control = 0;
    const ControlEvent *event = nullptr;
} telling;

double (*ask_rows)(Id, Id, int, int, double) = nullptr;
void (*draw_row_of)(Id, Id, int, float, float, float, float, long long) = nullptr;

/* A list whose rows the program may have. */
class ProgramRows {
public:
    bool by_program = false;
    virtual void own_row(Painter &p, int i, Rect r, StateMask states) = 0;
    virtual float own_height(int i, float width) const = 0;

protected:
    ~ProgramRows() = default;
};
template <class L>
class ListScript : public L, public ProgramRows {
public:
    explicit ListScript(Ui &ui) : L(ui) {}
    int count() const override {
        return asks() ? static_cast<int>(std::clamp(ask(FIN_ROWS_COUNT, 0, 0.0f), 0.0, 2.0e9)) : L::count();
    }
    float row_width() const override { return asks() ? static_cast<float>(ask(FIN_ROWS_WIDTH, 0, 0.0f)) : L::row_width(); }
    float height_of(int i, float width) const override {
        return asks() ? static_cast<float>(ask(FIN_ROWS_HEIGHT, i, width)) : L::height_of(i, width);
    }
    void draw_row(Painter &p, int i, Rect r, StateMask states) override {
        if (!by_program || !draw_row_of || !listening()) return L::draw_row(p, i, r, states);
        Inside in;
        Painter *before = std::exchange(painter, &p);
        const auto b = as<basic::Rect>(r);
        draw_row_of(number(this->id()), static_cast<Id>(this->control().user()), i, b.x, b.y, b.w, b.h,
                    static_cast<long long>(states));
        painter = before;
    }
    void own_row(Painter &p, int i, Rect r, StateMask states) override {
        if (i >= 0 && i < L::count()) L::draw_row(p, i, r, states);
    }
    float own_height(int i, float width) const override {
        return i >= 0 && i < L::count() ? L::height_of(i, width) : this->row_height;
    }

private:
    bool asks() const noexcept { return by_program && ask_rows && listening(); }
    double ask(int what, int row, float width) const {
        Inside in;
        return ask_rows(number(this->id()), static_cast<Id>(this->control().user()), what, row, width);
    }
};
class TreeScript : public ListScript<TreeView> {
public:
    using ListScript::ListScript;
    Vector<TreeNodeRef> all;    // by their numbers, which each has in its `data`
    static int number_of(const TreeNodeRef &n) { return n && n->data ? *std::static_pointer_cast<int>(n->data) : -1; }
};

/* A Dropdown whose program may say what there is to choose from when it opens. */
template <class D>
class ChoiceScript : public D {
public:
    explicit ChoiceScript(Ui &ui) : D(ui) {}
    std::function<void()> before_open;
    void open() override {
        if (before_open) before_open();
        if (this->alive()) D::open();
    }
};

template <class W>
class Scripted final : public W, public Script {
public:
    Scripted(Ui &ui, int flags, Id user) : W(ui), Script(number(W::id()), flags, user) {
        if constexpr (std::is_base_of_v<Button, W>) this->on_press = [this] { tell(FIN_TOLD_PRESS); };
        if constexpr (std::is_base_of_v<Edited, W>) {
            this->on_edit_begin = [this] { tell(FIN_TOLD_EDIT_BEGIN); };
            this->on_edit_end = [this] { tell(FIN_TOLD_EDIT_END); };
        }
        if constexpr (std::is_base_of_v<Checkbox, W> || std::is_base_of_v<Selectable, W>)
            this->on_change = [this](bool on) { tell(FIN_TOLD_CHANGE, on ? 1.0 : 0.0); };
        if constexpr (std::is_base_of_v<Slider, W>) this->on_change = [this](double v) { tell(FIN_TOLD_CHANGE, v); };
        if constexpr (std::is_base_of_v<RangeSlider, W>)
            this->on_change = [this](double low, double high) { tell(FIN_TOLD_CHANGE, low, high); };
        if constexpr (std::is_base_of_v<TextInput, W>) {
            this->on_change = [this](const std::string &v) { tell(FIN_TOLD_CHANGE, 0.0, 0.0, v.c_str()); };
            this->on_submit = [this](const std::string &v) { tell(FIN_TOLD_SUBMIT, 0.0, 0.0, v.c_str()); };
        }
        if constexpr (std::is_base_of_v<ListView, W>) {
            this->on_select = [this](int i) { tell(FIN_TOLD_CHANGE, i); };
            this->on_activate = [this](int i) { tell(FIN_TOLD_ACTIVATE, i, this->clicked_x()); };
        }
        if constexpr (std::is_base_of_v<TreeView, W>)
            this->on_open = [this](const TreeNodeRef &n) {
                if (const int i = TreeScript::number_of(n); i >= 0) tell(FIN_TOLD_OPEN, i, n->open ? 1.0 : 0.0);
            };
        if constexpr (std::is_base_of_v<Dropdown, W>) {
            this->on_change = [this](int i) { tell(FIN_TOLD_CHANGE, i); };
            this->before_open = [this] { tell(FIN_TOLD_OPEN); };
        }
        if constexpr (std::is_base_of_v<Split, W>) this->on_change = [this] { tell(FIN_TOLD_CHANGE); };
        if constexpr (std::is_base_of_v<Tabs, W>) this->on_change = [this](int i) { tell(FIN_TOLD_CHANGE, i); };
        if constexpr (std::is_base_of_v<Collapsing, W>) this->on_change = [this](bool on) { tell(FIN_TOLD_CHANGE, on ? 1.0 : 0.0); };
        if constexpr (std::is_base_of_v<Layer, W>) this->on_closed = [this] { tell(FIN_TOLD_CLOSED); };
        if constexpr (std::is_base_of_v<Dialog, W>) this->on_cancel = [this] { tell(FIN_TOLD_CLOSED); };
        if constexpr (std::is_base_of_v<NumberField, W>) this->on_value = [this](double v) { tell(FIN_TOLD_CHANGE, v); };
        if constexpr (std::is_base_of_v<RadioButton, W>)
            this->group()->on_change = [this](const std::string &v) { tell(FIN_TOLD_CHANGE, 0.0, 0.0, v.c_str()); };
    }

    Vec2 measure(std::optional<float> width) override {
        if (!has(FIN_CALL_MEASURE) || !calls.measure) return own_measure(width);
        Inside in;
        const fin_vec2 v = calls.measure(id_, user_, width.value_or(-1.0f));
        return vec2(v.x, v.y);
    }
    bool wraps() const override { return has(FIN_CALL_WRAPS) || W::wraps(); }
    bool hit(Vec2 point) override {
        if (!has(FIN_CALL_HAS_POINT) || !calls.has_point) return W::hit(point);
        const auto p = as<basic::Vec2>(point);
        Inside in;
        return calls.has_point(id_, user_, p.x, p.y) != 0;
    }
    bool on_event(const ControlEvent &e) override {
        const bool files = e.kind == ControlEventKind::files_over || e.kind == ControlEventKind::files_leave ||
                           e.kind == ControlEventKind::files_drop;
        return (files && listening()) || has(FIN_CALL_EVENT) ? tell_event(e) : W::on_event(e);
    }
    bool on_capture(const ControlEvent &e) override { return has(FIN_CALL_CAPTURE) ? tell_event(e) : W::on_capture(e); }
    void paint(Painter &p) override {
        if (!has(FIN_CALL_DRAW) || !draw_by(p, 0)) own_draw(p);
    }
    void paint_over(Painter &p) override {
        W::paint_over(p);
        if (has(FIN_CALL_DRAW_OVER)) draw_by(p, 1);
    }
    void gone() override {
        W::gone();
        forget_script(id_);
        if (!calls.destroyed) return;
        Inside in;
        calls.destroyed(id_, user_);
    }

    ProgramRows *rows_part() noexcept override {
        if constexpr (std::is_base_of_v<ProgramRows, W>) return this;
        else return nullptr;
    }
    TreeScript *tree_part() noexcept override {
        if constexpr (std::is_base_of_v<TreeScript, W>) return this;
        else return nullptr;
    }
    bool own_event(const ControlEvent &e) override {
        return e.phase == Phase::capture ? W::on_capture(e) : W::on_event(e);
    }
    Vec2 own_measure(std::optional<float> width) override {
        see_picture();
        return W::measure(width);
    }
    void own_draw(Painter &p) override {
        see_picture();
        W::paint(p);
    }

private:
    bool tell_event(const ControlEvent &e) {
        if (!calls.event) return false;
        Inside in;
        std::string text;
        const fin_event o = event_of(e, text);
        const Telling before = std::exchange(telling, {id_, &e});
        const bool done = calls.event(id_, user_, &o) != 0;
        telling = before;
        return done;
    }
    bool draw_by(Painter &p, int over) {
        if (!calls.draw) return false;
        Inside in;
        Painter *before = std::exchange(painter, &p);
        calls.draw(id_, user_, this->width(), this->height(), over);
        painter = before;
        return true;
    }
    /* A bitmap that was freed shows no more. */
    void see_picture() {
        if constexpr (std::is_base_of_v<Picture, W> || std::is_base_of_v<PictureButton, W>)
            if (this->image() && !this->ui().textures().bitmap(this->image()->texture())) this->set_image(nullptr);
    }
    static void forget_script(Id control);
};

struct ShortcutBridge final : ShortcutDelegate {
    bool shortcut(ShortcutId id, const Shortcut &s, WindowId window) override {
        if (!calls.shortcut || !listening()) return false;
        Inside in;
        return calls.shortcut(static_cast<Id>(id), static_cast<Id>(s.user), static_cast<int>(window)) != 0;
    }
};
#if defined(FINLET_C_APP)
struct AppBridge final : AppDelegate {
    static int call(int what, WindowId w) { return call_app(what, static_cast<int>(w)); }
    bool close_requested(WindowId w) override { return call(FIN_APP_CLOSE, w) != 0; }
    void window_closed(WindowId w) override { call(FIN_APP_CLOSED, w); }
    void window_left(WindowId w) override { call(FIN_APP_LEFT, w); }
    void frame(double) override { call(FIN_APP_FRAME, 0); }
};
#endif

struct Pictures final : ThemeImages {
    std::map<std::string, int, std::less<>> bitmaps;
    bool find(std::string_view name, TextureId &texture, Vec2 &size) override;
};

/* The system of a test: one screen, if the test has given it one, and a clipboard. */
class TestSystem final : public Platform {
public:
    Ui *ui = nullptr;
    std::optional<basic::Rect> screen;
    std::map<WindowId, basic::Vec2> places;    // of the windows, from window 0

    void answer() {
        for (const Event &e : std::exchange(answers_, {})) ui->handle(e);
    }

    PlatformCapabilities capabilities() const override {
        return {.windows = screen.has_value(), .popup_windows = screen.has_value(), .position_windows = screen.has_value()};
    }
    void request_clipboard_text(WindowId window) override { answer_later(EventType::clipboard_text, window, text_); }
    void set_clipboard_text(std::string_view text) override {
        text_ = text;
        image_.clear();
    }
    bool request_clipboard_image(WindowId window) override {
        answer_later(EventType::clipboard_image, window, image_);
        return true;
    }
    bool set_clipboard_image(const ClipboardImage &image) override {
        image_ = image.png;
        text_.clear();
        return true;
    }
    void set_cursor(WindowId, Cursor) override {}
    void start_text_input(WindowId, TextInputKind, basic::Rect) override {}
    void stop_text_input(WindowId) override {}
    basic::Rect work_area(WindowId window) override {
        const basic::Vec2 at = places[window];
        if (screen) return {screen->x - at.x, screen->y - at.y, screen->w, screen->h};
        const auto size = as<basic::Vec2>(ui->window_size(window));
        return {0.0f, 0.0f, size.x, size.y};
    }
    bool map_point(WindowId from, WindowId to, basic::Vec2 &at) override {
        const basic::Vec2 a = places[from], b = places[to];
        at = {at.x + a.x - b.x, at.y + a.y - b.y};
        return true;
    }
    WindowId create_window(const WindowDesc &desc) override {
        WindowId w = 1;
        while (ui->has_window(w)) ++w;
        const basic::Vec2 from = places[desc.parent];
        places[w] = {from.x + desc.rect.x, from.y + desc.rect.y};
        return w;
    }
    void destroy_window(WindowId window) override { places.erase(window); }
    void set_window_rect(WindowId window, basic::Rect r) override {
        if (window == 0) return;
        places[window] = {r.x, r.y};
        ui->set_window(window, vec2(r.w, r.h), 1.0f);
    }
    void set_window_title(WindowId, std::string_view) override {}
    void focus_window(WindowId) override {}
    bool open_url(std::string_view) override { return false; }
    void wake() override {}

private:
    void answer_later(EventType type, WindowId window, const std::string &text) {
        Event e;
        e.type = type;
        e.window = window;
        e.text = text;
        answers_.push_back(std::move(e));
    }
    std::string text_, image_;
    Vector<Event> answers_;
};

/* The program. */
struct Context {
    std::map<int, std::unique_ptr<Bridge>> bridges;    // (they outlive the tree)
    ShortcutBridge shortcuts;
    Pictures pictures;
    Vector<ThemeRef> themes{nullptr};
#if defined(FINLET_C_APP)
    AppBridge delegate;
    std::unique_ptr<App> app;
#endif
    TestSystem test;
    std::unique_ptr<Ui> own;
    Ui *ui = nullptr;
    double time = 0.0;
    bool ended = false;    // fin_end was called in a callback: what runs now goes on without the scripts
    // What an engine's Ui must not keep when the scripts end: it calls what is above.
    std::set<Id> controls;
    std::map<Id, Script *> scripts;
    std::set<ShortcutId> keys;

    ~Context() {
        Ui *u = own ? nullptr : std::exchange(ui, nullptr);
#if defined(FINLET_C_APP)
        if (app) u = nullptr;
#endif
        if (!u) return;
        for (ShortcutId id : keys) u->router().shortcuts().remove(id);
        for (Id id : std::exchange(controls, {}))
            if (Control *c = u->tree().get(id_of(id))) u->tree().destroy(*c);
    }
};
/* Never destroyed by itself: at the process's end the callbacks' language may be gone. */
std::unique_ptr<Context> &context = *new std::unique_ptr<Context>;
void Bridge::forget(Id control) {
    if (context) context->controls.erase(control);
}
template <class W>
void Scripted<W>::forget_script(Id control) {
    if (!context) return;
    context->controls.erase(control);
    context->scripts.erase(control);
}
bool listening() noexcept { return !context || !context->ended; }
/* The end that waited for the callbacks to return. */
void finish_end() {
    if (context && context->ended && callbacks_running == 0) fin_end();
}
std::string answer, error;
Brush brush;

Ui *ui() noexcept { return context && !context->ended ? context->ui : nullptr; }
Control *get(Id id) noexcept { return ui() ? ui()->tree().get(id_of(id)) : nullptr; }
Widget *widget_of(Id id) noexcept { return get(id) ? Widget::of(get(id)) : nullptr; }
Script *script_of(Id id) noexcept {
    if (!get(id)) return nullptr;
    auto it = context->scripts.find(id);
    return it == context->scripts.end() ? nullptr : it->second;
}
/* A new widget of the kinds W that has this name. */
template <class... W>
Id make_script(std::string_view kind, int flags, Id user) {
    Id id = 0;
    const auto one = [&]<class T>(T *) {
        if (id || kind != T::type) return;
        auto *w = new Scripted<T>(*ui(), flags, user);
        id = number(w->id());
        w->control().set_user(static_cast<std::uint64_t>(user));
        context->controls.insert(id);
        context->scripts[id] = w;
    };
    (one(static_cast<W *>(nullptr)), ...);
    return id;
}
bool give(Id control, const char *name, const FieldValue &value) {
    Widget *w = widget_of(control);
    if (!w || !name) {
        error = "no widget";
        return false;
    }
    return field(*w, name) == value || set_field(*w, name, value, &error);
}
TextureId texture_of(int bitmap) noexcept { return TextureId::finlet_texture(static_cast<std::uint64_t>(bitmap)); }
Bitmap *bitmap_of(int bitmap) noexcept { return ui() && bitmap > 0 ? ui()->textures().bitmap(texture_of(bitmap)).get() : nullptr; }

bool Pictures::find(std::string_view name, TextureId &texture, Vec2 &size) {
    auto it = bitmaps.find(name);
    Bitmap *b = it == bitmaps.end() ? nullptr : bitmap_of(it->second);
    if (!b) return false;
    texture = texture_of(it->second);
    size = vec2(static_cast<float>(b->width()), static_cast<float>(b->height()));
    return true;
}

void start(Ui &u) {
    context->ui = &u;
    ThemeRef theme = default_theme(u.tree().styles());
    u.tree().set_default_theme(theme);
}

std::filesystem::path path_of(const char *utf8) {
    std::string_view s = view(utf8);
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
bool read_file(const char *path, Vector<std::uint8_t> &out) {
    std::ifstream f(path_of(path), std::ios::binary | std::ios::ate);
    if (!f) return false;
    std::streamoff size = f.tellg();
    if (size < 0) return false;
    out.resize(static_cast<std::size_t>(size));
    f.seekg(0);
    return out.empty() || f.read(reinterpret_cast<char *>(out.data()), size).good();
}
bool write_file(const char *path, std::span<const std::uint8_t> bytes) {
    std::ofstream f(path_of(path), std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    f.close();
    return !f.fail();
}

int add_bitmap(Bitmap b, int smooth) {
    if (!ui() || b.pixels().empty()) return 0;
    TextureId id = ui()->textures().add(std::make_shared<Bitmap>(std::move(b)), smooth ? TextureFilter::linear : TextureFilter::nearest);
    return static_cast<int>(id.value);
}

StateMask states_of(const Control &c, long long states) noexcept {
    return states < 0 ? c.states() : static_cast<StateMask>(states);
}
WindowId window_of(int w) noexcept { return static_cast<WindowId>(w); }
/* What windows the program may have. (An engine's Ui has the engine's.) */
PlatformCapabilities windows_of() {
    Platform *p = ui() ? ui()->platform() : nullptr;
    bool own = p && context->own;
#if defined(FINLET_C_APP)
    own = own || (p && context->app);
#endif
    return own ? p->capabilities() : PlatformCapabilities{};
}

template <class E>
bool to_enum(float v, int count, E &out) noexcept {
    if (!(v >= 0.0f) || !(v < static_cast<float>(count))) return false;
    out = static_cast<E>(static_cast<int>(v));
    return true;
}

int keep(ThemeRef t) {
    if (!t) return 0;
    context->themes.push_back(std::move(t));
    return static_cast<int>(context->themes.size()) - 1;
}
ThemeRef theme_of(int n) {
    return n > 0 && static_cast<std::size_t>(n) < context->themes.size() ? context->themes[static_cast<std::size_t>(n)] : nullptr;
}

const char *ask([[maybe_unused]] int window, [[maybe_unused]] int what, [[maybe_unused]] const char *title,
                [[maybe_unused]] const char *folder,
                [[maybe_unused]] const char *name, [[maybe_unused]] const char *extension,
                [[maybe_unused]] const char *filters) {
#if defined(FINLET_C_APP)
    if (!ui() || !context->app || !context->app->system()) return nullptr;
    std::string_view rest = view(filters);
    auto next = [&rest] {
        std::size_t bar = rest.find('|');
        std::string_view part = rest.substr(0, bar);
        rest = bar == std::string_view::npos ? std::string_view() : rest.substr(bar + 1);
        return part;
    };
    Vector<FileFilter> list;
    while (!rest.empty()) {
        FileFilter f;
        f.name = next();
        f.patterns = next();
        if (!f.patterns.empty()) list.push_back(f);
    }
    FileDialog d;
    d.window = window_of(window);
    using Ask = FileDialog::Ask;
    d.ask = what < 0 ? Ask::save : what == FIN_ASK_FILES ? Ask::open_several : what == FIN_ASK_FOLDER ? Ask::folder : Ask::open;
    d.folder = view(folder);
    d.title = view(title);
    d.file_name = view(name);
    d.extension = view(extension);
    d.filters = list;
    answer.clear();
    for (const std::string &path : context->app->system()->ask_files(d)) answer += (answer.empty() ? "" : "\n") + path;
    if (!answer.empty()) return answer.c_str();
#endif
    return nullptr;
}

Vector<Vec2> points_of(const float *points, int count) {
    Vector<Vec2> out;
    for (int i = 0; points && i < count; ++i) out.push_back(vec2(points[2 * i], points[2 * i + 1]));
    return out;
}

std::size_t bytes_of(int width, int height) noexcept {
    return width > 0 && height > 0 ? static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4 : 0;
}
BlendMode blend_of(int blend) noexcept {
    return blend >= 0 && blend <= FIN_BLEND_REPLACE ? static_cast<BlendMode>(blend) : BlendMode::normal;
}

}  // namespace

bool finlet::use_for_c(Ui *u) {
    if (!u) {
        context.reset();
        return true;
    }
    finish_end();
    if (context) return false;
    context = std::make_unique<Context>();
    start(*u);
    return true;
}
void finlet::frame_for_c(double now) {
    finish_end();
    if (!context) return;
    context->time = now;
    call_app(FIN_APP_FRAME, 0);
}
void finlet::window_closed_for_c(WindowId window) {
    if (context) call_app(FIN_APP_CLOSED, static_cast<int>(window));
}

namespace {
template <class W>
W *as_a(Id id) {
    Widget *w = widget_of(id);
    return w ? w->as<W>() : nullptr;
}
Vector<TabPage *> pages_of(const Id *pages, int count) {
    Vector<TabPage *> out;
    for (int i = 0; pages && i < count; ++i)
        if (TabPage *page = as_a<TabPage>(pages[i])) out.push_back(page);
    return out;
}
Vector<TabSpot> spots_of(const Control &c, const Vector<TabPage *> &pages, float room) {
    DrawList none;
    return tab_spots(ui()->fonts(), Painter(none, ui()->fonts()).text_style(c, ui()->styles().find("tab")), pages, room);
}
}  // namespace

extern "C" {

void fin_callbacks(int (*event)(Id, Id, const fin_event *), fin_vec2 (*measure)(Id, Id, float),
                   void (*arrange)(Id, Id, float, float, float, float), void (*draw)(Id, Id, float, float, int),
                   int (*has_point)(Id, Id, float, float), void (*destroyed)(Id, Id), int (*shortcut)(Id, Id, int),
                   int (*app)(int, int)) {
    calls = {event, measure, arrange, draw, has_point, destroyed, shortcut, app};
}

// ---- the program ----

int fin_open([[maybe_unused]] const char *title, [[maybe_unused]] float width, [[maybe_unused]] float height,
             [[maybe_unused]] int renderer) {
    finish_end();
    if (context) {
        error = "there is a program already";
        return 0;
    }
#if defined(FINLET_C_APP)
    context = std::make_unique<Context>();
    context->app = std::make_unique<App>();
    WindowDesc desc;
    desc.title = view(title);
    desc.rect = {0.0f, 0.0f, width, height};
    if (renderer < 0 || renderer > 3 ||
        !context->app->open(desc, static_cast<RendererKind>(renderer), &context->delegate)) {
        error = context->app->system() ? "no window with this renderer could be made"
                                       : "there are no windows here (no X server, or a system that Finlet does not know yet)";
        context.reset();
        return 0;
    }
    start(context->app->ui());
    return 1;
#else
    error = "Finlet was built without windows";
    return 0;
#endif
}
int fin_open_test(float width, float height, float scale) {
    finish_end();
    if (context) return 0;
    context = std::make_unique<Context>();
    context->own = std::make_unique<Ui>(&context->test);
    context->test.ui = context->own.get();
    start(*context->own);
    ui()->set_window(0, vec2(width, height), scale);
    return 1;
}
void fin_end(void) {
    // (The controls' `destroyed` finds no program any more.)
    if (!context) return;
    if (callbacks_running > 0) {
        // What called the callback still uses all of it.
        context->ended = true;
        fin_quit();
        return;
    }
    if (context->own) context->ui = nullptr;
#if defined(FINLET_C_APP)
    if (context->app) context->ui = nullptr;
#endif
    context.reset();
}
int fin_step([[maybe_unused]] double wait) {
#if defined(FINLET_C_APP)
    finish_end();
    const bool on = context && context->app && context->app->step(wait);
    finish_end();
    return on && context;
#else
    return 0;
#endif
}
int fin_run(void) {
#if defined(FINLET_C_APP)
    if (context && context->app)
        return context->app->system()->run([](void *) { return calls.app && calls.app(FIN_APP_STEP, 0) != 0; }, nullptr);
#endif
    return 0;
}
void fin_animate(void) {
#if defined(FINLET_C_APP)
    if (context && context->app) context->app->animate();
#endif
}
void fin_quit(void) {
#if defined(FINLET_C_APP)
    if (context && context->app) context->app->quit();
#endif
}
double fin_now(void) {
#if defined(FINLET_C_APP)
    if (context && context->app) return context->app->now();
#endif
    return context ? context->time : 0.0;
}
const char *fin_renderer_name(void) {
#if defined(FINLET_C_APP)
    if (context && context->app && context->app->renderer()) {
        constexpr const char *names[] = {"", "OpenGL", "Direct3D 11", "Vulkan"};
        return names[static_cast<int>(context->app->renderer()->kind())];
    }
#endif
    return "";
}
const char *fin_error(void) { return error.c_str(); }

int fin_test_send(const fin_event *e) {
    constexpr EventType types[] = {EventType::pointer_move, EventType::pointer_down, EventType::pointer_up,
                                   EventType::pointer_leave, EventType::wheel, EventType::key_down, EventType::key_up,
                                   EventType::text, EventType::composition, EventType::window_resize,
                                   EventType::files_over, EventType::files_leave, EventType::files_drop};
    if (!ui() || !e || e->kind < 0 || e->kind >= static_cast<int>(std::size(types))) return 0;
    Event o;
    o.type = types[e->kind];
    o.window = window_of(e->window);
    o.time = e->time;
    o.pos = {e->x, e->y};
    o.size = {e->x, e->y};
    o.delta = {e->delta_x, e->delta_y};
    o.pressure = e->pressure;
    o.pointer = static_cast<std::uint64_t>(e->pointer);
    o.kind = static_cast<PointerKind>(e->pointer_kind);
    o.button = static_cast<PointerButton>(e->button);
    o.precise = e->precise != 0;
    o.repeat = e->repeat != 0;
    o.key = static_cast<Key>(e->key);
    o.codepoint = static_cast<char32_t>(e->codepoint);
    o.mods = static_cast<std::uint16_t>(e->mods);
    o.text = view(e->text);
    o.cursor = e->cursor;
    o.selection_length = e->selection;
    const bool taken = ui()->handle(o);
    finish_end();
    return taken;
}
int fin_test_frame(double now) {
    if (!ui() || !context->own) return 0;
    context->time = now;
    context->test.answer();
    call_app(FIN_APP_FRAME, 0);
    if (ui()) ui()->frame(now);
    finish_end();
    return 1;
}
int fin_test_triangles(int window) {
    if (!ui() || !context->own) return 0;
    std::size_t n = 0;
    for (const DrawData &d : ui()->frame(context->time).windows)
        if (d.window == window_of(window))
            for (const DrawList *l : d.lists) n += l->indices().size() / 3;
    finish_end();
    return static_cast<int>(n);
}

void fin_test_screen(float x, float y, float width, float height) {
    if (context && context->own) context->test.screen = basic::Rect{x, y, width, height};
}

// ---- windows ----

int fin_can_popup(void) { return windows_of().popup_windows; }
int fin_can_open(void) { return windows_of().windows; }
int fin_can_place(void) {
    const PlatformCapabilities can = windows_of();
    return can.windows && can.position_windows;
}
int fin_window_map(int from, int to, fin_vec2 *at) {
    if (!at || !fin_window_exists(from) || !fin_window_exists(to)) return 0;
    if (from == to) return 1;
    basic::Vec2 p{at->x, at->y};
    if (!ui()->platform() || !ui()->platform()->map_point(window_of(from), window_of(to), p)) return 0;
    *at = {p.x, p.y};
    return 1;
}
fin_four fin_window_work_area(int window) {
    if (!fin_window_exists(window)) return {};
    if (ui()->platform()) return four(as<Rect>(ui()->platform()->work_area(window_of(window))));
    const fin_vec2 size = fin_window_size(window);
    return {0.0f, 0.0f, size.x, size.y};
}
int fin_window_open([[maybe_unused]] const char *title, float x, float y, float width, float height,
                    [[maybe_unused]] int parent, [[maybe_unused]] int flags) {
    if (!ui()) return 0;
    const bool popup = (flags & FIN_WINDOW_POPUP) != 0;
    if (popup && (!fin_can_popup() || !fin_window_exists(parent))) return 0;
#if defined(FINLET_C_APP)
    if (context->app) {
        WindowDesc d;
        d.popup = popup;
        d.title = view(title);
        d.rect = {x, y, width, height};
        d.parent = window_of(std::max(parent, 0));
        d.resizable = (flags & FIN_WINDOW_FIXED) == 0;
        d.decorated = (flags & FIN_WINDOW_PLAIN) == 0;
        d.tool = (flags & FIN_WINDOW_TOOL) != 0;
        return static_cast<int>(context->app->open_window(d));
    }
#endif
    if (!context->own) return 0;
    WindowDesc desc;    // for a test
    desc.rect = {x, y, width, height};
    desc.parent = window_of(std::max(parent, 0));
    return static_cast<int>(ui()->open_window(desc));
}
int fin_window_close(int window) {
    if (!fin_window_exists(window)) return 0;
#if defined(FINLET_C_APP)
    if (context->app) {
        context->app->close_window(window_of(window));
        return 1;
    }
#endif
    if (!context->own) return 0;
    ui()->close_window(window_of(window));
    call_app(FIN_APP_CLOSED, window);
    finish_end();
    return 1;
}
int fin_window_exists(int window) { return ui() && window >= 0 && ui()->has_window(window_of(window)); }
void fin_window_title(int window, const char *title) {
    if (fin_window_exists(window) && ui()->platform()) ui()->platform()->set_window_title(window_of(window), view(title));
}
void fin_window_place(int window, float x, float y, float width, float height) {
    if (fin_window_exists(window) && ui()->platform()) ui()->platform()->set_window_rect(window_of(window), {x, y, width, height});
}
void fin_window_focus(int window) {
    if (fin_window_exists(window) && ui()->platform()) ui()->platform()->focus_window(window_of(window));
}
fin_vec2 fin_window_size(int window) { return ui() ? pair(ui()->window_size(window_of(window))) : fin_vec2{}; }
float fin_window_scale(int window) { return ui() ? ui()->window_scale(window_of(window)) : 1.0f; }
void fin_window_clear_color([[maybe_unused]] unsigned int color) {
#if defined(FINLET_C_APP)
    if (context && context->app) context->app->set_background(color_of(color));
#endif
}
int fin_window_save_picture([[maybe_unused]] int window, [[maybe_unused]] const char *path) {
#if defined(FINLET_C_APP)
    Vector<std::uint8_t> pixels;
    std::uint32_t w = 0, h = 0;
    if (!context || !context->app || !context->app->renderer() ||
        !context->app->renderer()->capture(window_of(window), pixels, w, h))
        return 0;
    Bitmap b(w, h);
    return b.write(b.bounds(), pixels, true) && write_file(path, b.encode_png());
#else
    return 0;
#endif
}

// ---- controls ----

Id fin_control_new(int layout, int flags, Id user) {
    if (!ui() || layout < 0 || layout > FIN_LAYOUT_CUSTOM) return 0;
    std::unique_ptr<Bridge> &b = context->bridges[flags];
    if (!b) b = std::make_unique<Bridge>(flags);
    Control &c = ui()->tree().create(static_cast<LayoutKind>(layout), b.get());
    c.set_user(static_cast<std::uint64_t>(user));
    context->controls.insert(number(c.id()));
    return number(c.id());
}
int fin_control_exists(Id control) { return get(control) != nullptr; }
int fin_control_destroy(Id control) {
    Control *c = get(control);
    return c && ui()->tree().destroy(*c);
}
int fin_control_add(Id parent, Id child, int index) {
    Control *p = get(parent), *c = get(child);
    return p && c && ui()->tree().add_child(*p, *c, index < 0 ? Tree::at_end : static_cast<std::size_t>(index));
}
int fin_control_detach(Id control) {
    Control *c = get(control);
    return c && ui()->tree().detach(*c);
}
Id fin_control_parent(Id control) {
    Control *c = get(control);
    return c && c->parent() ? number(c->parent()->id()) : 0;
}

int fin_set(Id control, int what, float a, float b, float c, float d) {
    Control *o = get(control);
    if (!o) return 0;
    const Vec2 v = vec2(a, b);
    const bool on = a != 0.0f;
    switch (what) {
    case FIN_POSITION: return o->set_position(v);
    case FIN_SIZE: return o->set_size(v);
    case FIN_MIN_SIZE: return o->set_min_size(v);
    case FIN_MAX_SIZE: {
        auto limit = [](float x) { return x < 0.0f ? unlimited : x; };
        return o->set_max_size(vec2(limit(a), limit(b)));
    }
    case FIN_ANCHOR: return a < 0.0f ? o->set_anchor(std::nullopt) : o->set_anchor(Anchor{a, b, c, d});
    case FIN_OFFSET: return o->set_offset(edges(a, b, c, d));
    case FIN_VISIBLE: o->set_visible(on); return 1;
    case FIN_GROW: return o->set_grow(a);
    case FIN_SHRINK: return o->set_shrink(a);
    case FIN_BASIS: return a < 0.0f ? o->set_basis(std::nullopt) : o->set_basis(a);
    case FIN_ALIGN_SELF:
    case FIN_JUSTIFY_SELF: {
        AlignSelf s{};
        if (!to_enum(a, 5, s)) return 0;
        what == FIN_ALIGN_SELF ? o->set_align_self(s) : o->set_justify_self(s);
        return 1;
    }
    case FIN_DIRECTION: o->set_direction(on ? Direction::column : Direction::row); return 1;
    case FIN_JUSTIFY: {
        Justify j{};
        if (!to_enum(a, 6, j)) return 0;
        o->set_justify(j);
        return 1;
    }
    case FIN_ALIGN: {
        Align s{};
        if (!to_enum(a, 4, s)) return 0;
        o->set_align(s);
        return 1;
    }
    case FIN_WRAP: o->set_wrap(on); return 1;
    case FIN_COLUMNS: return a >= 1.0f && a < 1.0e6f && o->set_columns(static_cast<std::uint32_t>(a));
    case FIN_SCROLL_AXES: o->set_scroll_axes(on, b != 0.0f); return 1;
    case FIN_SCROLL: return o->scroll_to(v);
    case FIN_Z:
        if (!(std::fabs(a) < 1.0e9f)) return 0;
        o->set_z(static_cast<std::int32_t>(a));
        return 1;
    case FIN_SCALE: return o->set_scale(a);
    case FIN_PIVOT: return o->set_pivot(v);
    case FIN_OPACITY: return o->set_opacity(a);
    case FIN_CLIPS: o->set_clips(on); return 1;
    case FIN_TAKES_POINTER: o->set_takes_pointer(on); return 1;
    case FIN_CURSOR: {
        Cursor s{};
        if (a < 0.0f) {
            o->set_cursor(std::nullopt);
            return 1;
        }
        if (!to_enum(a, static_cast<int>(Cursor::hidden) + 1, s)) return 0;
        o->set_cursor(s);
        return 1;
    }
    case FIN_DISABLED: o->set_disabled(on); return 1;
    case FIN_MODAL: o->set_modal(on); return 1;
    case FIN_FOCUSABLE: o->set_focusable(on); return 1;
    case FIN_DESIGN_SIZE: return a == 0.0f && b == 0.0f ? o->set_design_size(std::nullopt) : o->set_design_size(v);
    case FIN_PLACE: return o->move_to(v);
    case FIN_SHIFT: return o->set_shift(v);
    default: return 0;
    }
}
fin_four fin_get(Id control, int what) {
    const fin_four none{0.0f, 0.0f, 0.0f, 0.0f};
    Control *o = get(control);
    if (!o) return none;
    auto one = [](float v) { return fin_four{v, 0.0f, 0.0f, 0.0f}; };
    auto flag = [&](bool v) { return one(v ? 1.0f : 0.0f); };
    auto two = [](Vec2 v) {
        fin_vec2 p = pair(v);
        return fin_four{p.x, p.y, 0.0f, 0.0f};
    };
    auto ordinal = [&](auto e) { return one(static_cast<float>(e)); };
    switch (what) {
    case FIN_POSITION: return two(o->position());
    case FIN_SIZE: return two(o->size());
    case FIN_MIN_SIZE: return two(o->min_size_asked());
    case FIN_MAX_SIZE: {
        fin_four m = two(o->max_size());
        if (!std::isfinite(m.a)) m.a = -1.0f;
        if (!std::isfinite(m.b)) m.b = -1.0f;
        return m;
    }
    case FIN_ANCHOR: {
        auto a = o->anchor();
        return a ? fin_four{a->left, a->top, a->right, a->bottom} : one(-1.0f);
    }
    case FIN_OFFSET: return four(o->offset());
    case FIN_VISIBLE: return flag(o->visible());
    case FIN_GROW: return one(o->grow());
    case FIN_SHRINK: return one(o->shrink());
    case FIN_BASIS: return one(o->basis().value_or(-1.0f));
    case FIN_ALIGN_SELF: return ordinal(o->align_self());
    case FIN_JUSTIFY_SELF: return ordinal(o->justify_self());
    case FIN_DIRECTION: return ordinal(o->direction());
    case FIN_JUSTIFY: return ordinal(o->justify());
    case FIN_ALIGN: return ordinal(o->align());
    case FIN_WRAP: return flag(o->wrap());
    case FIN_COLUMNS: return ordinal(o->columns());
    case FIN_SCROLL_AXES: return {o->scrolls_x() ? 1.0f : 0.0f, o->scrolls_y() ? 1.0f : 0.0f, 0.0f, 0.0f};
    case FIN_SCROLL: return two(o->scroll_offset());
    case FIN_Z: return ordinal(o->z());
    case FIN_SCALE: return one(o->scale());
    case FIN_PIVOT: return two(o->pivot());
    case FIN_SHIFT: return two(o->shift());
    case FIN_OPACITY: return one(o->opacity());
    case FIN_CLIPS: return flag(o->clips());
    case FIN_TAKES_POINTER: return flag(o->takes_pointer());
    case FIN_CURSOR: return o->cursor() ? ordinal(*o->cursor()) : one(-1.0f);
    case FIN_DISABLED: return flag(o->disabled());
    case FIN_MODAL: return flag(o->modal());
    case FIN_FOCUSABLE: return flag(o->focusable());
    case FIN_DESIGN_SIZE: return o->design_size() ? two(*o->design_size()) : none;
    case FIN_RECT: return four(o->rect());
    case FIN_CONTENT_RECT: return four(o->content_rect());
    case FIN_WINDOW_RECT: return four(o->window_rect());
    case FIN_NEEDED_SIZE: return two(o->min_size());
    case FIN_VIEW_SIZE: return two(o->view_size());
    case FIN_CONTENTS_SIZE: return two(o->contents_size());
    case FIN_MAX_SCROLL: return two(o->max_scroll());
    case FIN_SHOWN: return flag(ui()->router().shows(*o) && o->shown());
    default: return none;
    }
}
void fin_mark_layout(Id control) {
    if (Control *c = get(control)) c->mark_layout();
}
int fin_place(Id control, float x, float y, float width, float height) {
    Control *c = get(control);
    return c && ui()->tree().place_rounded(*c, rect(x, y, width, height));
}
fin_vec2 fin_to_window(Id control, float x, float y) {
    Control *c = get(control);
    return c ? pair(c->to_window(vec2(x, y))) : fin_vec2{};
}
fin_vec2 fin_from_window(Id control, float x, float y) {
    Control *c = get(control);
    return c ? pair(c->from_window(vec2(x, y))) : fin_vec2{};
}
int fin_scroll_to_end(Id scroll) {
    Control *c = get(scroll);
    if (c) c->scroll_to_end();
    return c != nullptr;
}
int fin_reveal(Id scroll, Id inside) {
    Control *s = get(scroll), *c = get(inside);
    return s && c && s->reveal(*c);
}
int fin_root_add(Id control, int window) {
    Control *c = get(control);
    return c && fin_window_exists(window) && ui()->router().add_root(*c, window_of(window));
}
int fin_root_remove(Id control) {
    Control *c = get(control);
    return c && ui()->router().remove_root(*c);
}
int fin_window_of(Id control) {
    Control *c = get(control);
    std::optional<WindowId> w = c ? ui()->router().window_of(*c) : std::nullopt;
    return w ? static_cast<int>(*w) : -1;
}

// ---- widgets ----

Id fin_widget_new(const char *kind, int flags, Id user) {
    if (!ui()) return 0;
    return make_script<Label, Bullet, Button, Link, Selectable, ArrowButton, PictureButton, Checkbox, Toggle, RadioButton,
                       Slider, RangeSlider, ProgressBar, Spinner, Separator, Picture, RichText, TextInput, NumberField, SpinBox,
                       DragNumber, AngleField, ListScript<ListView>, TreeScript, Layer, MenuButton, MenuBar,
                       ChoiceScript<Dropdown>, ChoiceScript<ComboBox>, Dialog, Split, TabPage, Tabs, Collapsing,
                       InnerWindow, ZoomView>(view(kind), flags, user);
}
int fin_widget_calls(Id control, int flags) {
    Script *s = script_of(control);
    if (s) s->set_flags(flags);
    return s != nullptr;
}
// ---- menus and what else opens ----

namespace {

void (*item_pressed)(Id, int) = nullptr;
/* The items that are being put together, and those of the next level inside each other. */
struct NewMenu {
    Menu items;
    int count = 0;
} new_menu;

Layer *layer_of(Id id) {
    Widget *w = widget_of(id);
    return w ? w->as<Layer>() : nullptr;
}
/* A layer's popup, if it has one there. */
Layer *layer_with(Id id, int i) {
    Layer *l = layer_of(id);
    return l && i >= 0 && static_cast<std::size_t>(i) < l->depth() ? l : nullptr;
}
MenuPanel *panel_of(Id id, int i) {
    Layer *l = layer_with(id, i);
    Widget *w = l ? l->popup(static_cast<std::size_t>(i)) : nullptr;
    return w ? w->as<MenuPanel>() : nullptr;
}
MenuBar *bar_of(Id id) {
    Widget *w = widget_of(id);
    return w ? w->as<MenuBar>() : nullptr;
}
MenuTitle *title_of(Id id, int i) {
    const MenuBar *b = bar_of(id);
    const Vector<MenuTitle *> all = b ? b->titles() : Vector<MenuTitle *>();
    return i >= 0 && static_cast<std::size_t>(i) < all.size() ? all[static_cast<std::size_t>(i)] : nullptr;
}
void number_items(const Menu &items, Id control, int &next) {
    for (const MenuItemRef &item : items) {
        item->on_press = [control, i = next++] {
            if (!item_pressed || !listening()) return;
            Inside in;
            item_pressed(control, i);
        };
        if (item->items) number_items(*item->items, control, next);
    }
}
/* What was put together, telling of this control. */
void take_menu(Id control, Menu &items) {
    items = std::exchange(new_menu, {}).items;
    int next = 0;
    number_items(items, control, next);
}

}  // namespace

int fin_menu_add(const char *text, const char *shortcut, int depth, int flags) {
    Menu *under = &new_menu.items;
    for (; depth > 0; --depth) {
        if (under->empty() || !under->back()->items) return -1;
        under = &*under->back()->items;
    }
    MenuItemRef item = menu_item(view(text), {}, view(shortcut));
    item->checked = (flags & FIN_ITEM_CHECKED) != 0;
    item->enabled = (flags & FIN_ITEM_OFF) == 0;
    if (flags & FIN_ITEM_MENU) item->items.emplace();
    under->push_back(std::move(item));
    return new_menu.count++;
}
int fin_menu_give(Id control, int title) {
    Menu items;
    take_menu(control, items);
    if (MenuTitle *t = title_of(control, title)) return t->items = std::move(items), 1;
    Widget *w = widget_of(control);
    MenuButton *b = w ? w->as<MenuButton>() : nullptr;
    if (b) b->items = std::move(items);
    return b != nullptr;
}
void fin_menu_callback(void (*pressed)(Id, int)) { item_pressed = pressed; }
Id fin_menu_title(Id bar, const char *text) {
    MenuBar *b = bar_of(bar);
    if (!b) return 0;
    const int i = static_cast<int>(b->titles().size());
    return number(b->add_menu(view(text), {}, [bar, i] {
                       if (const Script *s = script_of(bar)) s->opens(i);
                   }).id());
}
int fin_menu_opened(Id bar) {
    const MenuBar *b = bar_of(bar);
    if (!b || !b->opened()) return -1;
    const Vector<MenuTitle *> all = b->titles();
    return static_cast<int>(std::find(all.begin(), all.end(), b->opened()) - all.begin());
}
Id fin_menu_layer(Id bar) {
    const MenuBar *b = bar_of(bar);
    const Layer *l = b ? b->menu() : nullptr;
    return l ? number(l->id()) : 0;
}

int fin_popup_open(Id control, int window) {
    Widget *w = widget_of(control);
    if (Layer *l = layer_of(control)) return l->open(window_of(window)), 1;
    Dialog *d = w ? w->as<Dialog>() : nullptr;
    if (d) d->open(window_of(window));
    return d != nullptr;
}
int fin_layer_put(Id layer, Id control, float x, float y, float width, float height, int beside) {
    Layer *l = layer_of(layer);
    Control *c = get(control);
    if (l && c) l->put(*c, rect(x, y, width, height), beside != 0);
    return l && c;
}
int fin_layer_menu(Id layer, float x, float y, float width, float height) {
    Menu items;
    take_menu(layer, items);
    Layer *l = layer_of(layer);
    if (!l) return 0;
    MenuPanel &panel = make<MenuPanel>(*ui(), *l, items, l->depth());
    l->put(panel, rect(x, y, width, height), l->depth() > 0);
    l->turn_to(panel);
    return 1;
}
int fin_layer_depth(Id layer) {
    const Layer *l = layer_of(layer);
    return l ? static_cast<int>(l->depth()) : 0;
}
Id fin_layer_popup(Id layer, int i) {
    const Layer *l = layer_with(layer, i);
    const Control *c = l ? l->popup_control(static_cast<std::size_t>(i)) : nullptr;
    return c ? number(c->id()) : 0;
}
int fin_layer_window(Id layer, int i) {
    const Layer *l = layer_with(layer, i);
    return l ? static_cast<int>(l->popup_window(static_cast<std::size_t>(i))) : 0;
}
fin_vec2 fin_layer_place(Id layer, int i) {
    const Layer *l = layer_with(layer, i);
    const auto p = l ? as<basic::Vec2>(l->popup_place(static_cast<std::size_t>(i))) : basic::Vec2{};
    return {p.x, p.y};
}
Id fin_layer_line(Id layer, int i, int line) {
    const MenuPanel *p = panel_of(layer, i);
    return p && line >= 0 && static_cast<std::size_t>(line) < p->lines().size()
               ? number(p->lines()[static_cast<std::size_t>(line)]->id())
               : 0;
}
int fin_layer_active(Id layer) {
    const Layer *l = layer_of(layer);
    for (int i = 0; l && l->active() && i < static_cast<int>(l->depth()); ++i)
        if (panel_of(layer, i) == l->active()) return i;
    return -1;
}
Id fin_widget_part(Id control, int part) {
    Widget *w = widget_of(control);
    if (!w) return 0;
    if (const Dialog *d = w->as<Dialog>(); d && part != FIN_PART_HEADER)
        return number(part == FIN_PART_BUTTONS ? d->buttons().id() : d->body().id());
    if (const Collapsing *c = w->as<Collapsing>(); c && part != FIN_PART_BUTTONS)
        return number(part == FIN_PART_HEADER ? c->header().id() : c->body().id());
    const InnerWindow *i = w->as<InnerWindow>();
    return i && part == FIN_PART_BODY ? number(i->body().id()) : 0;
}
Id fin_toast(const char *text, double seconds, int window) {
    return ui() ? number(toast(*ui(), view(text), seconds, window_of(window)).id()) : 0;
}
int fin_set_tooltip(Id control, const char *text) {
    Control *c = get(control);
    if (c) set_tooltip(*ui(), *c, view(text));
    return c != nullptr;
}

// ---- panes ----

int fin_split_add(Id split, Id pane, double weight, double size) {
    Split *s = as_a<Split>(split);
    Control *c = get(pane);
    return s && c && s->add_pane(*c, weight, size);
}
int fin_split_set(Id split, int i, double weight, double size) {
    Split *s = as_a<Split>(split);
    return s && i >= 0 && s->set_pane(static_cast<std::size_t>(i), weight, size);
}
double fin_split_get(Id split, int i, int what) {
    const Split *s = as_a<Split>(split);
    if (!s || i < 0) return 0.0;
    const auto at = static_cast<std::size_t>(i);
    if (what == FIN_PANE_SHOWN) return at < s->shown_sizes().size() ? static_cast<double>(s->shown_sizes()[at]) : 0.0;
    const Vector<double> all = what == FIN_PANE_SIZE ? s->sizes() : s->weights();
    return at < all.size() ? all[at] : 0.0;
}
int fin_split_drag(Id split, int i, float by) {
    Split *s = as_a<Split>(split);
    if (s && i >= 0) s->drag(static_cast<std::size_t>(i), by);
    return s && i >= 0;
}
int fin_tabs_add(Id tabs, Id page, int index) {
    Tabs *t = as_a<Tabs>(tabs);
    TabPage *p = as_a<TabPage>(page);
    return t && p && t->add_page(*p, index);
}
int fin_tabs_remove(Id tabs, Id page) {
    Tabs *t = as_a<Tabs>(tabs);
    TabPage *p = as_a<TabPage>(page);
    if (t && p) t->remove_page(*p);
    return t && p && !get(page);
}
fin_vec2 fin_tabs_spot(Id tabs, int i) {
    const Tabs *t = as_a<Tabs>(tabs);
    const Vector<TabSpot> all = t ? t->tab_places() : Vector<TabSpot>();
    if (i < 0 || static_cast<std::size_t>(i) >= all.size()) return {};
    return {all[static_cast<std::size_t>(i)].x, all[static_cast<std::size_t>(i)].width};
}
int fin_closable(Id control, int on) {
    Widget *w = widget_of(control);
    if (!w) return 0;
    std::function<void()> close;
    if (on)
        close = [control] {
            if (const Script *s = script_of(control)) s->closes();
        };
    if (TabPage *p = w->as<TabPage>()) {
        p->on_close = std::move(close);
        if (Control *up = p->control().parent()) up->mark_layout();
    } else if (InnerWindow *i = w->as<InnerWindow>()) {
        i->on_close = std::move(close);
        i->control().mark_layout();
    } else {
        return 0;
    }
    return 1;
}
int fin_inner_pull(Id control, int dx, int dy, float x, float y) {
    InnerWindow *i = as_a<InnerWindow>(control);
    if (i) i->pull(std::clamp(dx, -1, 1), std::clamp(dy, -1, 1), x, y);
    return i != nullptr;
}
int fin_zoom_show(Id control, Id content) {
    ZoomView *z = as_a<ZoomView>(control);
    Control *c = get(content);
    if (z && c) z->set_content(*c);
    return z && c && c->parent() == &z->control();
}
int fin_zoom_at(Id control, double zoom, double x, double y) {
    ZoomView *z = as_a<ZoomView>(control);
    if (z) z->zoom_at(zoom, x, y);
    return z != nullptr;
}
void fin_draw_divider(Id control, int upright) {
    const Control *c = get(control);
    if (c && painter) draw_divider(*painter, *c, upright != 0);
}
void fin_draw_tabs(Id control, const Id *pages, int count, int selected, float top, float room) {
    const Control *c = get(control);
    if (!c || !painter) return;
    const Vector<TabPage *> all = pages_of(pages, count);
    draw_tabs(*painter, *c, all, spots_of(*c, all, room), selected, top);
}
fin_vec2 fin_tab_spot(Id control, const Id *pages, int count, float room, int i) {
    const Control *c = get(control);
    if (!c) return {};
    const Vector<TabSpot> all = spots_of(*c, pages_of(pages, count), room);
    if (i < 0 || static_cast<std::size_t>(i) >= all.size()) return {};
    return {all[static_cast<std::size_t>(i)].x, all[static_cast<std::size_t>(i)].width};
}

// ---- lists ----

namespace {
ListView *list_of(Id id) {
    Widget *w = widget_of(id);
    return w ? w->as<ListView>() : nullptr;
}
TreeScript *tree_of(Id id) {
    Script *s = script_of(id);
    return s ? s->tree_part() : nullptr;
}
Dropdown *choices_of(Id id) {
    Widget *w = widget_of(id);
    return w ? w->as<Dropdown>() : nullptr;
}
ProgramRows *rows_of(Id id) {
    Script *s = script_of(id);
    return s ? s->rows_part() : nullptr;
}
}  // namespace

int fin_list_cut(Id control, int first) {
    if (first < 0) return 0;
    if (Dropdown *d = choices_of(control)) return d->cut_options(static_cast<std::size_t>(first)), 1;
    ListView *l = list_of(control);
    if (!l) return 0;
    if (TreeScript *t = tree_of(control)) {
        t->all.clear();
        t->nodes.clear();
        return 1;
    }
    if (static_cast<std::size_t>(first) < l->items.size()) l->items.resize(static_cast<std::size_t>(first));
    return 1;
}
int fin_list_add(Id control, const char *text) {
    if (Dropdown *d = choices_of(control)) return d->add_option(view(text)), 1;
    ListView *l = list_of(control);
    if (!l || tree_of(control)) return 0;
    l->items.emplace_back(view(text));
    return 1;
}
int fin_tree_add(Id control, const char *text, int depth, int open) {
    TreeScript *t = tree_of(control);
    if (!t) return -1;
    Vector<TreeNodeRef> *under = &t->nodes;
    for (; depth > 0; --depth) {
        if (under->empty()) return -1;
        under = &under->back()->children;
    }
    TreeNodeRef n = tree_node(view(text), {}, open != 0);
    const int i = static_cast<int>(t->all.size());
    n->data = std::make_shared<int>(i);
    under->push_back(n);
    t->all.push_back(std::move(n));
    return i;
}
int fin_list_changed(Id control, int first) {
    ListView *l = list_of(control);
    if (l) l->refresh(first);
    return l || choices_of(control);
}
void fin_list_callback(double (*ask)(Id, Id, int, int, double), void (*draw)(Id, Id, int, float, float, float, float, long long)) {
    ask_rows = ask;
    draw_row_of = draw;
}
int fin_list_by_program(Id control, int on) {
    ProgramRows *r = rows_of(control);
    if (r) r->by_program = on != 0;
    return r != nullptr;
}
void fin_list_own_row(Id control, int row, float x, float y, float width, float height, long long states) {
    if (ProgramRows *r = rows_of(control); r && painter)
        r->own_row(*painter, row, rect(x, y, width, height), static_cast<StateMask>(states));
}
float fin_list_own_height(Id control, int row, float width) {
    ProgramRows *r = rows_of(control);
    return r ? r->own_height(row, width) : 0.0f;
}
int fin_list_allow(Id control, int moves, int picks) {
    ListView *l = list_of(control);
    const Script *s = script_of(control);
    if (!l || !s) return 0;
    l->on_move = nullptr;
    l->on_pick = nullptr;
    if (moves) l->on_move = [s](int from, int to) { s->moved_row(from, to); };
    if (picks) l->on_pick = [s](int row) { s->picked(row); };
    return 1;
}
int fin_list_count(Id control) {
    const ListView *l = list_of(control);
    return l ? l->count() : 0;
}
int fin_list_chosen(Id control, int n) {
    const ListView *l = list_of(control);
    return l && n >= 0 && static_cast<std::size_t>(n) < l->selection().size() ? l->selection()[static_cast<std::size_t>(n)] : -1;
}
int fin_list_current(Id control) {
    const ListView *l = list_of(control);
    return l ? l->current() : -1;
}
int fin_list_set_chosen(Id control, const int *rows, int count, int current) {
    ListView *l = list_of(control);
    if (l) l->set_selection(rows && count > 0 ? Vector<int>(rows, rows + count) : Vector<int>(), current);
    return l != nullptr;
}
int fin_list_choose(Id control, int row, int keep, int extend) {
    ListView *l = list_of(control);
    if (l) l->choose(row, keep != 0, extend != 0);
    return l != nullptr;
}
int fin_list_reveal(Id control, int row) {
    ListView *l = list_of(control);
    if (l) l->reveal_row(row);
    return l != nullptr;
}
int fin_list_row_at(Id control, float y) {
    const ListView *l = list_of(control);
    return l ? l->row_at(y) : -1;
}
float fin_list_row_top(Id control, int row) {
    const ListView *l = list_of(control);
    return l ? l->row_top(row) : 0.0f;
}
Id fin_list_rows(Id control) {
    const ListView *l = list_of(control);
    if (!l) return 0;
    const Id id = number(l->rows().id());
    context->controls.insert(id);
    return id;
}
int fin_tree_node(Id control, int row) {
    const TreeScript *t = tree_of(control);
    return t && row >= 0 && row < static_cast<int>(t->shown_nodes().size())
               ? TreeScript::number_of(t->shown_nodes()[static_cast<std::size_t>(row)])
               : -1;
}
int fin_tree_open(Id control, int node, int open) {
    TreeScript *t = tree_of(control);
    if (!t || node < 0 || static_cast<std::size_t>(node) >= t->all.size()) return 0;
    const TreeNodeRef n = t->all[static_cast<std::size_t>(node)];
    t->set_open(n, open != 0);
    return 1;
}

// ---- motion ----

long long fin_motion_start(Id control, int what, float a, float b, double seconds, int how, double delay, int times, int back) {
    Control *c = get(control);
    Motion m;
    if (!c || !to_enum(static_cast<float>(how), static_cast<int>(Ease::spring) + 1, m.ease) || times < 0) return 0;
    m.seconds = seconds;
    m.delay = delay;
    m.times = times;
    m.back = back != 0;
    // (Its number is known only when it is made.)
    auto n = std::make_shared<long long>(0);
    const auto tell = [n](double way, int over) {
        if (!moved || !listening()) return;
        Inside in;
        moved(*n, way, over);
    };
    const auto done = [tell] { tell(1.0, 1); };
    if (what < 0) {
        *n = static_cast<long long>(ui()->animate(*c, m, [tell](float t) { tell(t, 0); }, done));
        return *n;
    }
    Moving part{};
    switch (what) {
    case FIN_OPACITY: part = Moving::opacity; break;
    case FIN_SCALE: part = Moving::scale; break;
    case FIN_SHIFT: part = Moving::shift; break;
    case FIN_POSITION: part = Moving::position; break;
    case FIN_SIZE: part = Moving::size; break;
    case FIN_MIN_SIZE: part = Moving::min_size; break;
    default: return 0;
    }
    *n = static_cast<long long>(ui()->animate(*c, part, vec2(a, b), m, done));
    return *n;
}
int fin_motion_stop(long long motion) { return ui() && ui()->stop_animation(static_cast<std::uint64_t>(motion)); }
void fin_motion_callback(void (*f)(long long, double, int)) { moved = f; }
void fin_motion_allow(int on) {
    if (ui()) ui()->set_motion(on != 0);
}
float fin_ease(int how, float t) {
    Ease e{};
    return to_enum(static_cast<float>(how), static_cast<int>(Ease::spring) + 1, e) ? ease(e, t) : t;
}

void fin_widget_callback(void (*f)(Id, Id, int, double, double, const char *)) { told = f; }
int fin_own_event(Id control) {
    Script *s = script_of(control);
    return s && telling.control == control && s->own_event(*telling.event);
}
fin_vec2 fin_own_measure(Id control, float width) {
    Script *s = script_of(control);
    return s ? pair(s->own_measure(width < 0.0f ? std::nullopt : std::optional(width))) : fin_vec2{0.0f, 0.0f};
}
void fin_own_draw(Id control) {
    Control *c = get(control);
    if (!c || !painter) return;
    if (Script *s = script_of(control)) return s->own_draw(*painter);
    const auto r = as<basic::Rect>(c->rect());
    painter->box(*c, rect(0.0f, 0.0f, r.w, r.h));
    painter->focus_ring(*c, rect(0.0f, 0.0f, r.w, r.h));
}
int fin_widget_set(Id control, const char *name, double value) {
    Widget *w = widget_of(control);
    // (A flag is a number for C.)
    const bool flag = w && name && std::holds_alternative<bool>(field(*w, name));
    return flag ? give(control, name, value != 0.0) : give(control, name, value);
}
int fin_widget_set_text(Id control, const char *name, const char *text) { return give(control, name, std::string(view(text))); }
double fin_widget_get(Id control, const char *name) {
    Widget *w = widget_of(control);
    const FieldValue v = w && name ? field(*w, name) : FieldValue();
    if (const bool *on = std::get_if<bool>(&v)) return *on ? 1.0 : 0.0;
    const double *n = std::get_if<double>(&v);
    return n ? *n : 0.0;
}
const char *fin_widget_text(Id control, const char *name) {
    Widget *w = widget_of(control);
    FieldValue v = w && name ? field(*w, name) : FieldValue();
    std::string *s = std::get_if<std::string>(&v);
    answer = s ? std::move(*s) : std::string();
    return answer.c_str();
}
int fin_widget_set_bitmap(Id control, int bitmap) {
    Widget *w = widget_of(control);
    ImageRef image;
    if (Bitmap *b = bitmap_of(bitmap))
        image = std::make_shared<Image>(texture_of(bitmap), vec2(static_cast<float>(b->width()), static_cast<float>(b->height())));
    if (Picture *p = w ? w->as<Picture>() : nullptr) p->set_image(std::move(image));
    else if (PictureButton *b = w ? w->as<PictureButton>() : nullptr) b->set_image(std::move(image));
    else return 0;
    return 1;
}
int fin_widget_choose(Id control, const char *value) {
    Widget *w = widget_of(control);
    if (ComboBox *c = w ? w->as<ComboBox>() : nullptr) return c->type_in(view(value)), 1;
    RadioButton *b = w ? w->as<RadioButton>() : nullptr;
    if (b) b->group()->set_value(view(value));
    return b != nullptr;
}
int fin_widget_do(Id control, const char *what, double value) {
    Widget *w = widget_of(control);
    if (!w) return 0;
    const std::string_view act = view(what);
    if (Button *b = w->as<Button>(); b && act == "press") return b->press(), 1;
    if (Checkbox *c = w->as<Checkbox>(); c && act == "toggle") return c->toggle(), 1;
    if (Slider *s = w->as<Slider>(); s && act == "choose") return s->choose(value), 1;
    if (RangeSlider *s = w->as<RangeSlider>(); s && act == "choose") return s->choose(value), 1;
    if (ListView *l = w->as<ListView>()) {
        if (act == "activate") return l->activate(static_cast<int>(value)), 1;
        for (auto [name, key] : {std::pair{"up", Key::up}, std::pair{"down", Key::down}, std::pair{"page_up", Key::page_up},
                                 std::pair{"page_down", Key::page_down}, std::pair{"home", Key::home}, std::pair{"end", Key::end}})
            if (act == name) return l->step(key);
        return 0;
    }
    if (Dropdown *d = w->as<Dropdown>()) {
        if (act == "choose") return d->choose(static_cast<int>(value)), 1;
        if (act == "open") return d->open(), 1;
    }
    if (Tabs *t = w->as<Tabs>(); t && act == "choose") return t->choose(static_cast<int>(value)), 1;
    if (Collapsing *c = w->as<Collapsing>(); c && act == "toggle") return c->toggle(), 1;
    if (InnerWindow *i = w->as<InnerWindow>(); i && act == "front") return i->bring_to_front(), 1;
    if (Layer *l = w->as<Layer>(); l && act == "close") return l->close(), 1;
    if (Dialog *d = w->as<Dialog>()) {
        if (act == "close") return d->close(), 1;
        if (act == "cancel") return d->cancel(), 1;
    }
    if (MenuBar *b = w->as<MenuBar>()) {
        const Vector<MenuTitle *> titles = b->titles();
        if (act == "next") return b->open_next(value < 0.0 ? -1 : 1), 1;
        if (act != "open" || !(value >= 0.0) || value >= static_cast<double>(titles.size())) return 0;
        return b->open_title(*titles[static_cast<std::size_t>(value)]), 1;
    }
    TextInput *t = w->as<TextInput>();
    if (!t) return 0;
    if (act == "submit") return t->submit(), 1;
    if (act == "undo") return t->undo();
    if (act == "redo") return t->redo();
    if (act == "copy") return t->copy(), 1;
    if (act == "cut") return t->cut(), 1;
    if (NumberField *n = w->as<NumberField>()) {
        if (act == "choose") return n->choose(value), 1;
        if (act == "step") return n->step_by(value), 1;
    }
    if (DragNumber *d = w->as<DragNumber>(); d && act == "type") return d->start_typing(), 1;
    return 0;
}
int fin_rich_clear(Id control) {
    Widget *w = widget_of(control);
    RichText *t = w ? w->as<RichText>() : nullptr;
    if (t) t->set_spans({});
    return t != nullptr;
}
int fin_rich_add(Id control, const char *text, int how, unsigned int color, unsigned int background,
                 unsigned int underline_color, float size, const char *family, const char *link) {
    Widget *w = widget_of(control);
    RichText *t = w ? w->as<RichText>() : nullptr;
    if (!t) return 0;
    TextSpan s;
    s.text = view(text);
    s.bold = how & FIN_SPAN_BOLD;
    s.italic = how & FIN_SPAN_ITALIC;
    s.code = how & FIN_SPAN_CODE;
    s.strike = how & FIN_SPAN_STRIKE;
    s.underline = how & FIN_SPAN_WAVY ? Underline::wavy : how & FIN_SPAN_UNDERLINE ? Underline::line : Underline::none;
    if (color) s.color = color_of(color);
    if (background) s.background = color_of(background);
    if (underline_color) s.underline_color = color_of(underline_color);
    s.size = size;
    s.family = view(family);
    s.link = view(link);
    Vector<TextSpan> all = t->spans();
    all.push_back(std::move(s));
    t->set_spans(std::move(all));
    return 1;
}
const char *fin_rich_text(Id control) {
    Widget *w = widget_of(control);
    RichText *t = w ? w->as<RichText>() : nullptr;
    answer = t ? t->text() : std::string();
    return answer.c_str();
}
int fin_rich_links(Id control, int links) {
    Widget *w = widget_of(control);
    RichText *t = w ? w->as<RichText>() : nullptr;
    Script *s = script_of(control);
    if (!t || !s) return 0;
    t->on_link = links ? std::function<void(const std::string &)>([s](const std::string &v) { s->followed(v); }) : nullptr;
    return 1;
}
int fin_field_get(Id control, int what) {
    Widget *w = widget_of(control);
    TextInput *t = w ? w->as<TextInput>() : nullptr;
    if (!t) return 0;
    const auto count = [t](std::size_t bytes) {
        int n = 0;
        for (std::size_t i = 0; i < bytes; ++n) next_code_point(t->text(), i);
        return n;
    };
    if (what == FIN_FIELD_CARET) return count(t->caret());
    if (what == FIN_FIELD_BEGIN) return count(t->selection().first);
    if (what == FIN_FIELD_END) return count(t->selection().second);
    DragNumber *d = w->as<DragNumber>();
    return what == FIN_FIELD_TYPING && d && d->typing();
}
const char *fin_field_text(Id control, int what) {
    Widget *w = widget_of(control);
    TextInput *t = w ? w->as<TextInput>() : nullptr;
    answer.clear();
    if (t && what == FIN_FIELD_SELECTED) answer = t->selected_text();
    if (t && what == FIN_FIELD_COMPOSITION) answer = t->composition();
    DragNumber *d = t ? w->as<DragNumber>() : nullptr;
    if (d && what == FIN_FIELD_SHOWN) answer = d->shown_text();
    return answer.c_str();
}
int fin_field_select(Id control, int begin, int end) {
    Widget *w = widget_of(control);
    TextInput *t = w ? w->as<TextInput>() : nullptr;
    if (!t) return 0;
    const auto place = [t](int characters) {
        std::size_t i = 0;
        while (characters-- > 0 && i < t->text().size()) next_code_point(t->text(), i);
        return i;
    };
    t->select(place(begin), place(end));
    return 1;
}
int fin_field_insert(Id control, const char *text) {
    Widget *w = widget_of(control);
    TextInput *t = w ? w->as<TextInput>() : nullptr;
    if (t) t->insert(view(text));
    return t != nullptr;
}

// ---- styles ----

int fin_name(const char *text) { return ui() ? static_cast<int>(ui()->styles().name(view(text)).id) : 0; }
int fin_declare_value(const char *name, int kind, int layout) {
    if (!ui() || kind < 0 || kind > FIN_STYLE_FONT) return 0;
    return static_cast<int>(ui()->styles().declare_value(view(name), static_cast<StyleKind>(kind), layout != 0).id);
}
int fin_declare_part(const char *name) { return ui() ? static_cast<int>(ui()->styles().declare_part(view(name)).id) : 0; }
long long fin_declare_state(const char *name) {
    return ui() ? static_cast<long long>(ui()->styles().declare_state(view(name))) : 0;
}
int fin_declare_type(const char *name, int base) {
    return ui() ? static_cast<int>(ui()->styles().declare_type(view(name), name_of(base)).id) : 0;
}
int fin_set_type(Id control, int type) {
    Control *c = get(control);
    return c && c->set_type(name_of(type));
}
int fin_set_classes(Id control, const char *names) {
    Control *c = get(control);
    return c && c->set_classes(view(names));
}
int fin_set_state(Id control, long long state, int on) {
    Control *c = get(control);
    return c && c->set_state(static_cast<StateMask>(state), on != 0);
}
long long fin_states(Id control) {
    Control *c = get(control);
    return c ? static_cast<long long>(c->states()) : 0;
}
int fin_style_set_number(Id control, int name, float value) {
    Control *c = get(control);
    return c && c->set_style(name_of(name), value);
}
int fin_style_set_sides(Id control, int name, float left, float top, float right, float bottom) {
    Control *c = get(control);
    return c && c->set_style(name_of(name), edges(left, top, right, bottom));
}
int fin_style_set_color(Id control, int name, unsigned int color) {
    Control *c = get(control);
    return c && c->set_style(name_of(name), color_of(color));
}
int fin_style_set_font(Id control, int name, int font) {
    Control *c = get(control);
    return c && c->set_style(name_of(name), FontRef{{}, static_cast<std::uint64_t>(font)});
}
int fin_style_set_json(Id control, int name, const char *json) {
    Control *c = get(control);
    if (!c) return 0;
    const std::optional<StyleValue> v = parse_style_value(view(json), error);
    if (!v) return 0;
    if (c->set_style(name_of(name), *v)) return 1;
    error = std::string(c->tree().styles()->text(name_of(name))) + " cannot be that";
    return 0;
}
int fin_style_clear(Id control, int name) {
    Control *c = get(control);
    if (c) c->clear_style(name_of(name));
    return c != nullptr;
}
float fin_style_number(Id control, int name, int part, long long states, float fallback) {
    Control *c = get(control);
    return c ? c->style(name_of(name), name_of(part), states_of(*c, states)).value_or(fallback) : fallback;
}
unsigned int fin_style_color(Id control, int name, int part, long long states, unsigned int fallback) {
    Control *c = get(control);
    if (!c) return fallback;
    // (Who draws gets the colour of the moment, who asks the one that it will be.)
    const StyleName value = name_of(name), of = name_of(part);
    if (painter) {
        const std::optional<Color> now = c->color_now(value, of, states_of(*c, states));
        return now ? number(*now) : fallback;
    }
    const Color *found = c->style(value, of, states_of(*c, states)).get<Color>();
    return found ? number(*found) : fallback;
}
fin_four fin_style_sides(Id control, int name, int part, long long states) {
    Control *c = get(control);
    return four(c ? c->style(name_of(name), name_of(part), states_of(*c, states)).value_or(edges(0, 0, 0, 0)) : edges(0, 0, 0, 0));
}
fin_text_look fin_style_text(Id control, int part, long long states) {
    Control *c = get(control);
    if (!c) return {0, 16.0f, 0xffffffffu};
    DrawList none;
    TextBox t = Painter(none, ui()->fonts()).text_style(*c, name_of(part), states_of(*c, states));
    return {static_cast<int>(t.font), t.size, number(t.color)};
}
Id fin_control_at(int window, float x, float y, int below) {
    Control *c = ui() ? control_at(ui()->router(), window_of(window), vec2(x, y), below) : nullptr;
    return c ? number(c->id()) : 0;
}
const char *fin_selector_of(Id control) {
    static std::string text;
    Control *c = get(control);
    text = c ? selector_of(*c) : std::string();
    return text.c_str();
}
const char *fin_style_explain(Id control) {
    static std::string text;
    Control *c = get(control);
    text = c ? style_text(*c) : std::string();
    return text.c_str();
}
int fin_theme_default(int light, int look) {
    if (!ui()) return 0;
    const ThemeLook as = look == 1 ? ThemeLook::slate : look == 2 ? ThemeLook::coral : ThemeLook::tide;
    return keep(default_theme(ui()->tree().styles(), light ? ThemeKind::light : ThemeKind::dark, as));
}
int fin_theme_parse(const char *json, int base) {
    if (!ui()) return 0;
    ThemeRef b = theme_of(base);
    return keep(parse_theme(ui()->tree().styles(), view(json), error, b.get(), &context->pictures));
}
void fin_theme_picture(const char *name, int bitmap) {
    if (ui()) context->pictures.bitmaps[std::string(view(name))] = bitmap;
}
int fin_set_theme(Id control, int theme) {
    if (!ui() || (theme != 0 && !theme_of(theme))) return 0;
    if (control == 0) return ui()->tree().set_default_theme(theme_of(theme));
    Control *c = get(control);
    return c && c->set_theme(theme_of(theme));
}
int fin_set_style_parent(Id root, Id control) {
    Control *c = get(root);
    return c && c->set_style_parent(id_of(control));
}

// ---- input ----

int fin_focus(Id control) {
    Control *c = get(control);
    return c && ui()->router().focus(*c);
}
void fin_clear_focus(int window) {
    if (ui()) ui()->router().clear_focus(window_of(window));
}
Id fin_focused(int window) {
    Control *c = ui() ? ui()->router().focused(window_of(window)) : nullptr;
    return c ? number(c->id()) : 0;
}
int fin_focus_next(int window, int back) { return ui() && ui()->router().focus_next(window_of(window), back != 0); }
int fin_capture(Id control, long long pointer) {
    Control *c = get(control);
    return c && ui()->router().capture(*c, static_cast<std::uint64_t>(pointer));
}
void fin_release(Id control, long long pointer) {
    if (Control *c = get(control)) ui()->router().release(*c, static_cast<std::uint64_t>(pointer));
}
int fin_start_drag(Id control, long long payload, long long pointer) {
    Control *c = get(control);
    return c && ui()->router().start_drag(*c, static_cast<std::uint64_t>(payload), static_cast<std::uint64_t>(pointer));
}
int fin_cancel_drag(long long pointer) { return ui() && ui()->router().cancel_drag(static_cast<std::uint64_t>(pointer)); }
Id fin_hovered(long long pointer) {
    Control *c = ui() ? ui()->router().hovered(static_cast<std::uint64_t>(pointer)) : nullptr;
    return c ? number(c->id()) : 0;
}
int fin_pointer_at(Id control, long long pointer, fin_vec2 *at) {
    const Control *c = get(control);
    const int window = fin_window_of(control);
    if (!c || !at || window < 0) return 0;
    std::optional<Vec2> p = ui()->router().position(window_of(window), static_cast<std::uint64_t>(pointer));
    if (!p) return 0;
    *at = pair(c->from_window(*p));
    return 1;
}
void fin_text_input(Id control, int kind, float x, float y, float width, float height) {
    Control *c = get(control);
    if (c && kind >= 0 && kind <= static_cast<int>(TextInputKind::password))
        ui()->set_text_input(*c, static_cast<TextInputKind>(kind), rect(x, y, width, height));
}
void fin_text_input_end(Id control) {
    if (Control *c = get(control)) ui()->stop_text_input(*c);
}
void fin_copy(const char *text) {
    if (ui()) ui()->copy(view(text));
}
int fin_copy_bitmap(int bitmap) {
    Bitmap *b = bitmap_of(bitmap);
    return b && ui()->copy_image(*b);
}
void fin_ask_bitmap(int window) {
    if (ui()) ui()->ask_image(window_of(window));
}
int fin_asked_bitmap(int smooth) {
    if (!ui()) return 0;
    const std::optional<std::string> file = ui()->take_image();
    return file ? fin_bitmap_decode(file->data(), static_cast<int>(file->size()), smooth) : -1;
}
int fin_paste(Id control) {
    Control *c = get(control);
    return c && ui()->paste(*c);
}
long long fin_shortcut(int character, int key, int mods, Id scope, long long user) {
    if (!ui() || (scope != 0 && !get(scope))) return 0;
    Shortcut s;
    s.character = static_cast<char32_t>(character);
    s.key = static_cast<Key>(key);
    s.mods = static_cast<std::uint16_t>(mods);
    s.scope = id_of(scope);
    s.user = static_cast<std::uint64_t>(user);
    ShortcutId id = ui()->router().shortcuts().add(s, context->shortcuts);
    if (id) context->keys.insert(id);
    return static_cast<long long>(id);
}
int fin_shortcut_remove(long long shortcut) {
    if (!ui()) return 0;
    context->keys.erase(static_cast<ShortcutId>(shortcut));
    return ui()->router().shortcuts().remove(static_cast<ShortcutId>(shortcut));
}
int fin_key(const char *name) { return static_cast<int>(key_named(view(name))); }
const char *fin_key_name(int key) {
    return key > 0 && key < static_cast<int>(Key::count_) ? key_name(static_cast<Key>(key)) : "";
}

// ---- the system ----

const char *fin_ask_open(int window, int what, const char *title, const char *folder, const char *filters) {
    return ask(window, std::max(what, 0), title, folder, "", "", filters);
}
const char *fin_ask_save(int window, const char *title, const char *folder, const char *name, const char *extension,
                         const char *filters) {
    return ask(window, -1, title, folder, name, extension, filters);
}
int fin_in_browser(void) {
#if defined(__EMSCRIPTEN__)
    return context && context->app;
#else
    return 0;
#endif
}
int fin_browse([[maybe_unused]] const char *accept, [[maybe_unused]] int several) {
#if defined(FINLET_C_APP)
    if (context && context->app) return context->app->system()->browse(view(accept), several != 0);
#endif
    return 0;
}
const char *fin_browsed(void) {
#if defined(FINLET_C_APP)
    static std::string path;
    if (context && context->app)
        if (std::optional<std::string> p = context->app->system()->browsed()) {
            path = std::move(*p);
            return path.c_str();
        }
#endif
    return nullptr;
}
int fin_download([[maybe_unused]] const char *path) {
#if defined(FINLET_C_APP)
    if (context && context->app) return context->app->system()->download(std::string(view(path)));
#endif
    return 0;
}
int fin_open_url(const char *url) { return ui() && ui()->platform() && ui()->platform()->open_url(view(url)); }

// ---- text ----

int fin_font_load(const char *path, int face) {
    Vector<std::uint8_t> file;
    if (!ui() || !read_file(path, file)) return 0;
    return static_cast<int>(ui()->fonts().add(file, face));
}
int fin_font_decode(const void *file, int size, int face) {
    if (!ui() || !file || size <= 0) return 0;
    return static_cast<int>(
        ui()->fonts().add({static_cast<const std::uint8_t *>(file), static_cast<std::size_t>(size)}, face));
}
int fin_font_family(const char *name, int font) {
    if (!ui() || view(name).empty()) return 0;
    ui()->fonts().set_family(ui()->styles().name(view(name)), static_cast<FontId>(font));
    return 1;
}
int fin_font_default(void) { return ui() ? static_cast<int>(ui()->fonts().default_font()) : 0; }
float fin_font_baseline(int font, float size) {
    return ui() ? ui()->fonts().baseline(static_cast<FontId>(font), size) : size;
}
float fin_text_width(int font, float size, const char *text) {
    return ui() ? ui()->fonts().width(static_cast<FontId>(font), size, view(text)) : 0.0f;
}
int fin_text_offset(int font, float size, const char *text, float x) {
    return ui() ? static_cast<int>(ui()->fonts().offset_at(static_cast<FontId>(font), size, view(text), x)) : 0;
}
fin_vec2 fin_text_size(int font, float size, const char *text, float wrap) {
    if (!ui()) return {};
    TextLines lines;
    ui()->fonts().lay_out(static_cast<FontId>(font), size, view(text), {std::max(wrap, 0.0f)}, lines);
    return pair(lines.size);
}
int fin_text_lines(int font, float size, const char *text, float wrap, int *out, int room) {
    if (!ui()) return 0;
    TextLines lines;
    ui()->fonts().lay_out(static_cast<FontId>(font), size, view(text), {std::max(wrap, 0.0f)}, lines);
    int at = 0;
    for (const TextLine &l : lines.lines) {
        if (!out || at + 2 > room) break;
        out[at++] = static_cast<int>(l.begin);
        out[at++] = static_cast<int>(l.end);
    }
    return static_cast<int>(lines.lines.size());
}

// ---- drawing ----

void fin_draw_save(void) {
    if (painter) painter->save();
}
void fin_draw_restore(void) {
    if (painter) painter->restore();
}
void fin_draw_move(float x, float y) {
    if (painter) painter->translate(vec2(x, y));
}
void fin_draw_zoom(float scale) {
    if (painter) painter->zoom(scale);
}
void fin_draw_fade(float opacity) {
    if (painter) painter->fade(opacity);
}
void fin_draw_clip(float x, float y, float width, float height) {
    if (painter) painter->push_clip(rect(x, y, width, height));
}
void fin_draw_unclip(void) {
    if (painter) painter->pop_clip();
}
void fin_draw_rect(float x, float y, float width, float height, float radius, unsigned int color) {
    if (painter) painter->fill_rect(rect(x, y, width, height), color_of(color), radius);
}
void fin_draw_gradient(float x, float y, float width, float height, float radius, const unsigned int *colors,
                       const float *at, int count, float from_x, float from_y, float to_x, float to_y) {
    if (!painter || !colors || count < 2) return;
    Color all[Gradient::most];
    const std::size_t n = std::min(static_cast<std::size_t>(count), Gradient::most);
    for (std::size_t i = 0; i < n; ++i) all[i] = color_of(colors[i]);
    painter->fill_rect(rect(x, y, width, height),
                       gradient({all, n}, vec2(from_x, from_y), vec2(to_x, to_y), {at, at ? n : 0}), radius);
}
void fin_draw_shadow(float x, float y, float width, float height, float radius, float blur, unsigned int color) {
    if (painter) painter->shadow(rect(x, y, width, height), {vec2(0.0f, 0.0f), blur, 0.0f, color_of(color)}, radius);
}
void fin_draw_frame(float x, float y, float width, float height, float radius, float line, unsigned int color) {
    if (painter) painter->stroke_rect(rect(x, y, width, height), line, color_of(color), radius);
}
void fin_draw_line(float x0, float y0, float x1, float y1, float line, unsigned int color) {
    if (painter) painter->line(vec2(x0, y0), vec2(x1, y1), line, color_of(color));
}
void fin_draw_lines(const float *points, int count, float line, unsigned int color, int closed) {
    if (painter) painter->polyline(points_of(points, count), line, color_of(color), closed != 0);
}
void fin_draw_smooth(const float *points, int count, float line, unsigned int color, int closed) {
    if (painter) painter->smooth_line(points_of(points, count), line, color_of(color), closed != 0);
}
void fin_draw_curve(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, float line,
                    unsigned int color) {
    if (painter) painter->curve(vec2(x0, y0), vec2(x1, y1), vec2(x2, y2), vec2(x3, y3), line, color_of(color));
}
void fin_draw_shape(const float *points, int count, unsigned int color) {
    if (painter) painter->fill_convex(points_of(points, count), color_of(color));
}
void fin_draw_bitmap(int bitmap, float x, float y, float width, float height, unsigned int tint) {
    if (painter && bitmap_of(bitmap))
        painter->image(rect(x, y, width, height), texture_of(bitmap), vec2(0.0f, 0.0f), vec2(1.0f, 1.0f), color_of(tint));
}
void fin_draw_bitmap_part(int bitmap, float x, float y, float width, float height, float from_x, float from_y,
                          float from_width, float from_height, unsigned int tint) {
    Bitmap *b = bitmap_of(bitmap);
    if (!painter || !b) return;
    auto w = static_cast<float>(b->width()), h = static_cast<float>(b->height());
    painter->image(rect(x, y, width, height), texture_of(bitmap), vec2(from_x / w, from_y / h),
                   vec2((from_x + from_width) / w, (from_y + from_height) / h), color_of(tint));
}
void fin_draw_box(Id control, float x, float y, float width, float height, int part, long long states) {
    Control *c = get(control);
    if (painter && c) painter->box(*c, rect(x, y, width, height), name_of(part), states_of(*c, states));
}
void fin_draw_focus_ring(Id control, float x, float y, float width, float height) {
    Control *c = get(control);
    if (painter && c) painter->focus_ring(*c, rect(x, y, width, height));
}
float fin_draw_text(int font, float size, const char *text, float x, float baseline, unsigned int color) {
    return painter ? painter->text(static_cast<FontId>(font), size, view(text), vec2(x, baseline), color_of(color)) : x;
}
void fin_draw_text_box(int font, float size, const char *text, float x, float y, float width, float height,
                       unsigned int color, int align_x, int align_y, int flags) {
    if (!painter) return;
    auto align = [](int a) { return a == FIN_MIDDLE ? TextAlign::center : a == FIN_STOP ? TextAlign::end : TextAlign::start; };
    TextBox t;
    t.font = static_cast<FontId>(font);
    t.size = size;
    t.color = color_of(color);
    t.x = align(align_x);
    t.y = align(align_y);
    t.wrap = (flags & FIN_TEXT_WRAP) != 0;
    t.overflow = flags & FIN_TEXT_SHORTEN ? TextOverflow::ellipsis : flags & FIN_TEXT_CLIP ? TextOverflow::clip : TextOverflow::visible;
    painter->text(view(text), rect(x, y, width, height), t);
}

// ---- bitmaps ----

int fin_bitmap_new(int width, int height, int smooth) {
    if (width <= 0 || height <= 0) return 0;
    return add_bitmap(Bitmap(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)), smooth);
}
int fin_bitmap_load(const char *path, int smooth) {
    Vector<std::uint8_t> file;
    if (!read_file(path, file)) {
        error = "the file could not be read";
        return 0;
    }
    int b = add_bitmap(Bitmap::decode(file), smooth);
    if (b == 0) error = "no picture that Finlet can read (PNG, JPEG, BMP, GIF)";
    return b;
}
int fin_bitmap_decode(const void *file, int size, int smooth) {
    if (!file || size <= 0) return 0;
    return add_bitmap(Bitmap::decode({static_cast<const std::uint8_t *>(file), static_cast<std::size_t>(size)}), smooth);
}
int fin_bitmap_save(int bitmap, const char *path) {
    Bitmap *b = bitmap_of(bitmap);
    if (b && write_file(path, b->encode_png())) return 1;
    error = "the file could not be written";
    return 0;
}
const char *fin_bitmap_base64(int bitmap) {
    static std::string text;
    text.clear();
    Bitmap *b = bitmap_of(bitmap);
    if (!b || b->width() <= 0) return nullptr;
    const Vector<std::uint8_t> file = b->encode_png();
    if (file.empty()) return nullptr;
    text = to_base64(file);
    return text.c_str();
}
int fin_bitmap_from_base64(const char *text, int smooth) {
    Vector<std::uint8_t> file;
    if (!from_base64(view(text), file)) {
        error = "this is no base64";
        return 0;
    }
    const int b = add_bitmap(Bitmap::decode(file), smooth);
    if (b == 0) error = "no picture that Finlet can read (PNG, JPEG, BMP, GIF)";
    return b;
}
int fin_bitmap_free(int bitmap) { return ui() && ui()->textures().remove(texture_of(bitmap)); }
int fin_bitmap_width(int bitmap) {
    Bitmap *b = bitmap_of(bitmap);
    return b ? static_cast<int>(b->width()) : 0;
}
int fin_bitmap_height(int bitmap) {
    Bitmap *b = bitmap_of(bitmap);
    return b ? static_cast<int>(b->height()) : 0;
}
unsigned int fin_bitmap_pixel(int bitmap, int x, int y) {
    Bitmap *b = bitmap_of(bitmap);
    return b ? number(b->pixel(x, y)) : 0;
}
int fin_bitmap_read(int bitmap, int x, int y, int width, int height, void *pixels) {
    Bitmap *b = bitmap_of(bitmap);
    return b && pixels && b->read({x, y, width, height}, {static_cast<std::uint8_t *>(pixels), bytes_of(width, height)});
}
int fin_bitmap_write(int bitmap, int x, int y, int width, int height, const void *pixels) {
    Bitmap *b = bitmap_of(bitmap);
    return b && pixels && b->write({x, y, width, height}, {static_cast<const std::uint8_t *>(pixels), bytes_of(width, height)});
}
void fin_bitmap_fill(int bitmap, int x, int y, int width, int height, unsigned int color, int blend) {
    if (Bitmap *b = bitmap_of(bitmap)) b->fill({x, y, width, height}, color_of(color), blend_of(blend));
}
void fin_bitmap_flood(int bitmap, int x, int y, unsigned int color, int tolerance) {
    if (Bitmap *b = bitmap_of(bitmap))
        b->flood_fill(x, y, color_of(color), static_cast<std::uint8_t>(std::clamp(tolerance, 0, 255)));
}
void fin_brush(unsigned int color, float hardness, float spacing, float flow, int blend) {
    brush = {color_of(color), hardness, spacing, flow, blend_of(blend)};
}
void fin_bitmap_dab(int bitmap, float x, float y, float diameter) {
    if (Bitmap *b = bitmap_of(bitmap)) b->dab(x, y, diameter, brush);
}
float fin_bitmap_stroke(int bitmap, float x0, float y0, float diameter0, float x1, float y1, float diameter1, float carry) {
    if (Bitmap *b = bitmap_of(bitmap)) b->stroke(x0, y0, diameter0, x1, y1, diameter1, brush, carry);
    return carry;
}
float fin_bitmap_curve(int bitmap, float x0, float y0, float diameter0, float cx, float cy, float x1, float y1,
                       float diameter1, float carry) {
    if (Bitmap *b = bitmap_of(bitmap)) b->stroke_curve(x0, y0, diameter0, cx, cy, x1, y1, diameter1, brush, carry);
    return carry;
}
void fin_bitmap_blend(int to, int x, int y, int from, int from_x, int from_y, int width, int height, float opacity,
                      int blend) {
    Bitmap *t = bitmap_of(to), *f = bitmap_of(from);
    if (t && f) t->blend(*f, {from_x, from_y, width, height}, x, y, opacity, blend_of(blend));
}

}  // extern "C"
