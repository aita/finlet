#include "finlet/popups.hpp"

#include <algorithm>
#include <map>
#include <utility>

#include "finlet/form.hpp"

namespace finlet {

namespace {

constexpr std::int32_t z_popup = 1000, z_dialog = 900, z_toast = 1500, z_tip = 2000;

Vector<ControlId>::iterator find_id(Vector<ControlId> &all, ControlId id) noexcept {
    return std::find(all.begin(), all.end(), id);
}
template <class W>
W *widget_at(Ui &ui, ControlId id) noexcept {
    Widget *w = Widget::of(ui.tree().get(id));
    return w ? w->as<W>() : nullptr;
}
/* The type that a theme's rules know it by. */
void give_type(Widget &w, std::string_view name) {
    Styles &names = w.ui().styles();
    StyleName t = names.find(name);
    if (!names.is_type(t)) t = names.declare_type(name);
    w->set_type(t);
}

}  // namespace

/* What the popups of one Ui share: which are open, and the tooltip. */
struct PopupState : Popups {
    explicit PopupState(Ui &u) noexcept : ui(u) {}

    Ui &ui;
    Vector<ControlId> layers, dialogs;
    double key_time = -1.0;    // of the last key a menu took, or of a press that opened a list
    ControlId tip_owner, tip;
    struct Tip {
        ControlId control;
        std::string text;
    };
    std::map<std::uint32_t, Tip> tips;    // of the controls that are no widgets, by their index
    std::uint64_t tip_timer = 0;

    /* Whether an "enter" is of a pointer that moved, not of a menu that came under it: only the
       first may take the place of what the keys chose. (The second has the time of the last move.) */
    bool moved(const ControlEvent &e) const noexcept { return e.time > key_time; }

    void frame() override;
    void window_left(WindowId window) override {
        const Vector<ControlId> open = layers;
        for (ControlId id : open)
            if (Layer *l = widget_at<Layer>(ui, id))
                if (l->home_ == window &&
                    std::any_of(l->popups_.begin(), l->popups_.end(), [](const Layer::Popup &p) { return p.window != 0; }))
                    l->close();
    }
    /* A window is gone, and what was open in it: as if the user had closed that. */
    void window_closed(WindowId window) override {
        const Vector<ControlId> open = layers, asked = dialogs;
        for (ControlId id : open)
            if (Layer *l = widget_at<Layer>(ui, id))
                if (l->home_ == window || std::any_of(l->popups_.begin(), l->popups_.end(), [window](const Layer::Popup &p) {
                        return p.window == window;
                    }))
                    l->close();
        for (ControlId id : asked)
            if (Dialog *d = widget_at<Dialog>(ui, id))
                if (d->home() == window) d->cancel();
    }

    /* The text for a control, or null. */
    const std::string *tip_of(Control &c) const {
        if (const Widget *w = Widget::of(&c)) return w->tooltip.empty() ? nullptr : &w->tooltip;
        const auto at = tips.find(c.id().index);
        return at == tips.end() || !(at->second.control == c.id()) ? nullptr : &at->second.text;
    }
    void hide_tip();
    void show_tip();
};

namespace {
PopupState &state_of(Ui &ui) {
    detail::use_popups(ui);
    return static_cast<PopupState &>(*ui.popups());
}
}  // namespace

void detail::use_popups(Ui &ui) {
    if (!ui.popups()) ui.set_popups(std::make_unique<PopupState>(ui));
}

// ---- menus ----

bool MenuItem::run() {
    refresh();
    if (!enabled) return false;
    if (const std::function<void()> f = on_press) f();    // (it may give the item another)
    return true;
}

MenuItemRef menu_item(std::string_view text, std::function<void()> on_press, std::string_view shortcut) {
    auto item = std::make_shared<MenuItem>();
    item->text = text;
    item->on_press = std::move(on_press);
    item->shortcut = shortcut;
    return item;
}
MenuItemRef submenu(std::string_view text, Menu items) {
    MenuItemRef item = menu_item(text);
    item->items = std::move(items);
    return item;
}
MenuItemRef separator() { return menu_item("-"); }

MenuItemRef find_item(const Menu &menu, std::string_view path) noexcept {
    for (const MenuItemRef &item : menu) {
        if (item->is_separator() || !path.starts_with(item->text)) continue;
        const std::string_view rest = path.substr(item->text.size());
        if (rest.empty()) return item;
        if (rest.front() != '/' || !item->items) continue;
        if (MenuItemRef found = find_item(*item->items, rest.substr(1))) return found;
    }
    return nullptr;
}

std::string shortcut_text(std::string_view keys) {
    std::string out(keys);
    bool first = true;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] == '+') {
            first = true;
            continue;
        }
        if (first && out[i] >= 'a' && out[i] <= 'z') out[i] = static_cast<char>(out[i] - 'a' + 'A');
        first = false;
    }
    return out;
}

Layer::Layer(Ui &ui, std::function<void()> closed) : Is(ui, LayoutKind::custom), on_closed(std::move(closed)) {
    Control &c = control();
    c.set_anchor(Anchor::full());
    c.set_modal(true);
    c.set_z(z_popup);
    c.set_focusable(true);
}

void Layer::show_over(WindowId window) {
    home_ = window;
    show(window);
    state_of(ui()).layers.push_back(id());
}
void Layer::open(WindowId window) {
    const Control *focus = ui().router().focused(window);
    before_ = focus ? focus->id() : ControlId{};
    show_over(window);
}

Control *Layer::popup_control(std::size_t i) const noexcept { return ui().tree().get(popups_[i].widget); }

basic::Vec2 Layer::wanted(Control &popup) const {
    Widget *w = Widget::of(&popup);
    MenuPanel *menu = w ? w->as<MenuPanel>() : nullptr;
    return finlet::as<basic::Vec2>(menu ? menu->wanted() : popup.min_size());
}

void Layer::put(Control &popup, Rect anchor, bool beside) {
    const auto at = finlet::as<basic::Rect>(anchor);
    popups_.push_back({popup.id(), at, beside, 0, {}});
    ui().tree().add_child(control(), popup);
    Platform *platform = ui().platform();
    if (inside_only || !platform || !platform->capabilities().popup_windows) return;
    basic::Vec2 size = wanted(popup);
    const auto room = finlet::as<basic::Vec2>(ui().window_size(home_));
    if (!beside) size.x = std::max(size.x, at.w);
    float x = beside ? at.x + at.w : at.x, y = beside ? at.y : at.y + at.h;
    if (x + size.x <= room.x && y + size.y <= room.y) return;
    const basic::Rect area = platform->work_area(home_);
    size = {std::min(size.x, area.w), std::min(size.y, area.h)};
    if (beside && x + size.x > area.x + area.w && at.x - size.x >= area.x) x = at.x - size.x;
    if (!beside && y + size.y > area.y + area.h && at.y - size.y >= area.y) y = at.y - size.y;
    x = std::max(area.x, std::min(x, area.x + area.w - size.x));
    y = std::max(area.y, std::min(y, area.y + area.h - size.y));
    WindowDesc desc;
    desc.popup = true;
    desc.parent = home_;
    desc.rect = {x, y, size.x, size.y};
    const WindowId window = ui().open_window(desc);
    if (window == 0) return;
    ui().tree().detach(popup);
    popup.set_anchor(Anchor::full());
    popup.set_style(style::radius, 0.0f);    // (the window has corners)
    ui().router().add_root(popup, window);
    popups_.back().window = window;
    // (Wayland's compositor may have moved it, to keep it on the screen.)
    basic::Vec2 at_last;
    popups_.back().place = platform->map_point(window, home_, at_last) ? at_last : basic::Vec2{x, y};
}

Rect Layer::place_of(std::size_t level, const Widget &inside) const noexcept {
    const auto r = finlet::as<basic::Rect>(inside->window_rect());
    const basic::Vec2 p = popups_[level].place;
    return rect(r.x + p.x, r.y + p.y, r.w, r.h);
}

MenuPanel *Layer::active() const noexcept { return widget_at<MenuPanel>(ui(), active_); }
void Layer::turn_to(MenuPanel &panel) {
    active_ = panel.id();
    ui().router().focus(control());
}

void Layer::cut(std::size_t count) {
    while (popups_.size() > count) {
        // (Out of the list first: closing its window is told to every layer.)
        const Popup p = popups_.back();
        popups_.pop_back();
        if (Control *c = ui().tree().get(p.widget)) ui().tree().destroy(*c);
        if (p.window != 0) ui().close_window(p.window);
    }
}

void Layer::place(Rect content) {
    const auto room = finlet::as<basic::Rect>(content);
    for (const Popup &p : popups_) {
        Control *popup = ui().tree().get(p.widget);
        if (p.window != 0 || !popup) continue;
        const basic::Rect a = p.anchor;
        basic::Vec2 size = wanted(*popup);
        size = {std::min(size.x, room.w), std::min(size.y, room.h)};
        float x, y;
        if (p.beside) {
            x = a.x + a.w + size.x <= room.w || a.x < size.x ? a.x + a.w : a.x - size.x;
            y = a.y;
        } else {
            size.x = std::max(size.x, std::min(a.w, room.w));
            x = a.x;
            y = a.y + a.h + size.y <= room.h || a.y < size.y ? a.y + a.h : a.y - size.y;
        }
        ui().tree().place(*popup, rect(std::max(0.0f, std::min(x, room.w - size.x)),
                                       std::max(0.0f, std::min(y, room.h - size.y)), size.x, size.y));
    }
}

bool Layer::on_event(const ControlEvent &e) {
    if (e.kind == ControlEventKind::dismiss || (e.kind == ControlEventKind::down && e.target == id())) {
        close();
        return true;
    }
    if ((e.kind == ControlEventKind::key || e.kind == ControlEventKind::confirm) && e.target == id())
        if (MenuPanel *menu = active()) return menu->on_event(e);
    return false;
}

void Layer::close() {
    if (!alive()) return;
    Ui &u = ui();
    const ControlId before = before_;
    if (!destroy()) return;
    if (Control *c = u.tree().get(before)) u.router().focus(*c);
    call(on_closed);
}

void Layer::gone() {
    while (!popups_.empty()) {
        const Popup p = popups_.back();
        popups_.pop_back();
        if (p.window == 0) continue;    // (it goes with the layer)
        if (Control *c = ui().tree().get(p.widget)) ui().tree().destroy(*c);
        ui().close_window(p.window);
    }
    Vector<ControlId> &all = state_of(ui()).layers;
    if (auto at = find_id(all, id()); at != all.end()) all.erase(at);
}

void Layer::describe(Fields &f) { f.flag("inside_only", inside_only); }

MenuLine::MenuLine(Ui &ui, MenuPanel &menu, MenuItemRef item)
    : Is(ui, LayoutKind::place, "MenuItem"), menu_(menu), item_(std::move(item)) {
    control().set_disabled(!item_->enabled);
}

Vec2 MenuLine::measure(std::optional<float>) {
    const TextBox how = look();
    const auto s = finlet::as<basic::Vec2>(text_size(ui().fonts(), item_->text, how));
    const float gap = number("gap", 8.0f), mark = how.size + gap;
    float w = s.x;
    if (!item_->shortcut.empty()) {
        const TextBox keys = look("shortcut");
        w += 3.0f * gap + ui().fonts().width(keys.font, keys.size, shortcut_text(item_->shortcut));
    }
    if (item_->items) w += mark;
    return vec2(w + mark, s.y);
}

bool MenuLine::on_event(const ControlEvent &e) {
    switch (e.kind) {
    case ControlEventKind::enter:
        if (state_of(ui()).moved(e)) menu_.point(*this);
        return true;
    case ControlEventKind::down:
    case ControlEventKind::up: return true;    // (also of a press that began on the title)
    case ControlEventKind::click: menu_.choose(*this); return true;
    default: return false;
    }
}

void MenuLine::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    const TextBox how = look();
    const float mark = how.size + number("gap", 8.0f);
    if (item_->checked) {
        const float s = how.size, top = in.y + (in.h - s) * 0.5f;
        const Vec2 points[] = {vec2(in.x + s * 0.1f, top + s * 0.5f), vec2(in.x + s * 0.38f, top + s * 0.78f),
                               vec2(in.x + s * 0.88f, top + s * 0.22f)};
        p.polyline(points, 1.6f, how.color);
    }
    p.text(item_->text, rect(in.x + mark, in.y, std::max(in.w - mark, 0.0f), in.h), how);
    if (!item_->shortcut.empty()) {
        TextBox keys = look("shortcut");
        keys.x = TextAlign::end;
        p.text(shortcut_text(item_->shortcut), control().content_rect(), keys);
    }
    if (item_->items) {
        const float x = in.x + in.w - 4.0f, y = in.y + in.h * 0.5f;
        const Vec2 points[] = {vec2(x - 2.0f, y - 4.0f), vec2(x + 3.0f, y), vec2(x - 2.0f, y + 4.0f)};
        p.fill_convex(points, how.color);
    }
}

MenuPanel::MenuPanel(Ui &ui, Layer &layer, const Menu &items, std::size_t level)
    : Is(ui, LayoutKind::panel, "MenuPanel"), layer_(layer), level_(level), view_(&make<Scroll>(ui)),
      column_(&make<VBox>(ui)) {
    for (const MenuItemRef &item : items) {
        item->refresh();
        if (item->is_separator()) column_->add<Separator>();
        else lines_.push_back(&column_->add<MenuLine>(*this, item));
    }
    view_->add_child(*column_);
    view_->control().set_focusable(false);
    view_->control().set_anchor(Anchor::full());
    add_child(*view_);
}

Vec2 MenuPanel::wanted() {
    const auto own = finlet::as<basic::Vec2>(control().min_size());
    const auto all = finlet::as<basic::Vec2>((*column_)->min_size());
    return vec2(own.x, own.y + all.y);
}

void MenuPanel::point(MenuLine &line, bool open_it) {
    if (current_ == &line && layer_.depth() == level_ + 1 + (line.item()->items ? 1 : 0)) return;
    if (current_) current_->set_state("current", false);
    current_ = &line;
    line.set_state("current", true);
    // (A menu that was just opened is not laid out yet.)
    if (const std::optional<WindowId> window = ui().router().window_of(control())) ui().router().layout(*window);
    view_->control().reveal(line.control());
    layer_.cut(level_ + 1);
    if (open_it) open_items(line);
    layer_.turn_to(*this);    // (not one that was cut)
}

void MenuPanel::open_items(MenuLine &line) {
    const MenuItem &item = *line.item();
    if (!item.items || !item.enabled) return;
    const auto at = finlet::as<basic::Rect>(layer_.place_of(level_, line));
    MenuPanel &sub = make<MenuPanel>(ui(), layer_, *item.items, level_ + 1);
    layer_.put(sub, rect(at.x, at.y - 5.0f, at.w, at.h), true);
}

void MenuPanel::choose(MenuLine &line) {
    if (!line.item()->enabled) return;
    if (line.item()->items) return point(line);
    const MenuItemRef item = line.item();
    layer_.close();
    item->run();
}

void MenuPanel::step(int by) {
    const auto n = static_cast<int>(lines_.size());
    if (n == 0) return;
    int at = by > 0 ? -1 : n;
    for (int i = 0; i < n; ++i)
        if (lines_[static_cast<std::size_t>(i)] == current_) at = i;
    for (int k = 0; k < n; ++k) {
        at = ((at + by) % n + n) % n;
        MenuLine &line = *lines_[static_cast<std::size_t>(at)];
        if (line.item()->enabled) return point(line, false);
    }
}

bool MenuPanel::on_event(const ControlEvent &e) {
    switch (e.kind) {
    case ControlEventKind::down:
    case ControlEventKind::up:
    case ControlEventKind::click: return true;
    case ControlEventKind::confirm:
        if (!current_) return false;
        choose(*current_);
        return true;
    case ControlEventKind::key: break;
    default: return false;
    }
    state_of(ui()).key_time = e.time;
    switch (e.key) {
    case Key::down:
    case Key::up: step(e.key == Key::down ? 1 : -1); return true;
    case Key::right: {
        if (!current_ || !current_->item()->items) return false;
        if (layer_.depth() == level_ + 1) open_items(*current_);    // (the pointer may have opened them)
        if (layer_.depth() == level_ + 1) return true;
        if (Widget *sub = layer_.popup(level_ + 1))
            if (MenuPanel *menu = sub->as<MenuPanel>()) {
                layer_.turn_to(*menu);
                menu->step(1);
            }
        return true;
    }
    case Key::left: {
        if (level_ == 0) return false;
        Layer &layer = layer_;
        const std::size_t level = level_;
        if (Widget *up = layer.popup(level - 1))
            if (MenuPanel *menu = up->as<MenuPanel>()) layer.turn_to(*menu);
        layer.cut(level);
        return true;
    }
    default: return false;    // (Enter and Space: the confirm)
    }
}

Layer &open_menu(Ui &ui, const Menu &items, WindowId window, Rect below, std::function<void()> on_closed) {
    Layer &layer = make<Layer>(ui, std::move(on_closed));
    MenuPanel &panel = make<MenuPanel>(ui, layer, items);
    layer.open(window);
    layer.put(panel, below);
    layer.turn_to(panel);
    return layer;
}

Layer &popup_menu(Widget &owner, const Menu &items, Vec2 at, std::function<void()> on_closed) {
    Ui &ui = owner.ui();
    const WindowId window = ui.router().window_of(owner.control()).value_or(0);
    const auto p = finlet::as<basic::Vec2>(owner->to_window(at));
    return open_menu(ui, items, window, rect(p.x, p.y, 0.0f, 0.0f), std::move(on_closed));
}

namespace {

/* The items of a menu in a file. */
void menu_fields(Fields &f, std::string_view name, Menu &menu) {
    if (f.reading()) menu.clear();
    f.objects(name, menu.size(), [&menu](std::size_t i, Fields &one) {
        if (one.reading()) menu.push_back(std::make_shared<MenuItem>());
        MenuItem &item = *menu[i];
        one.text("text", item.text);
        if (one.reading() || !item.shortcut.empty()) one.text("shortcut", item.shortcut);
        if (one.reading() || item.checked) one.flag("checked", item.checked);
        if (one.reading() || !item.enabled) one.flag("enabled", item.enabled);
        if (Shortcut keys; one.reading() && !item.shortcut.empty() && !parse_shortcut(item.shortcut, keys))
            one.fail("shortcut", "no keys are '" + item.shortcut + "'");
        if (one.reading() ? one.has("items") : item.items.has_value()) {
            if (one.reading()) item.items.emplace();
            menu_fields(one, "items", *item.items);
        }
    });
}

}  // namespace

MenuButton::MenuButton(Ui &ui, std::string_view text, Menu menu) : Is(ui, text), items(std::move(menu)) {}

void MenuButton::press() {
    Button::press();
    if (!alive()) return;
    const auto r = finlet::as<basic::Rect>(control().window_rect());
    open_menu(ui(), items, ui().router().window_of(control()).value_or(0), rect(r.x, r.y, 0.0f, r.h + 2.0f));
}
Vec2 MenuButton::measure(std::optional<float>) {
    const TextBox how = look();
    return vec2(ui().fonts().width(how.font, how.size, text()) + how.size * 1.1f + 1.0f, line_height(how));
}
void MenuButton::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    TextBox how = look();
    how.overflow = TextOverflow::ellipsis;
    const float s = how.size;
    p.text(text(), rect(in.x, in.y, std::max(in.w - s * 1.1f, 0.0f), in.h), how);
    draw_arrow(p, Side::down, vec2(in.x + in.w - s * 0.35f, in.y + in.h * 0.5f), s * 0.3f, how.color);
}
void MenuButton::describe(Fields &f) {
    std::string t = text();
    f.text("text", t);
    menu_fields(f, "items", items);
    if (f.reading()) set_text(t);
}

MenuTitle::MenuTitle(Ui &ui, MenuBar &bar, std::string_view text, Menu menu)
    : Is(ui, LayoutKind::place, "MenuTitle"), items(std::move(menu)), bar_(bar.id()), text_(text) {}
Vec2 MenuTitle::measure(std::optional<float>) { return text_size(ui().fonts(), text_, look()); }
bool MenuTitle::on_event(const ControlEvent &e) {
    if (e.kind != ControlEventKind::down || e.button != PointerButton::left) return false;
    if (MenuBar *bar = widget_at<MenuBar>(ui(), bar_)) bar->open_title(*this);
    return true;
}
void MenuTitle::paint(Painter &p) {
    Widget::paint(p);
    TextBox how = look();
    how.x = TextAlign::center;
    p.text(text_, control().content_rect(), how);
}

namespace {

/* Stands over a title while a menu is open: the pointer there opens that title's. */
class TitleSpot : public Is<TitleSpot, Widget> {
public:
    static constexpr const char *type = "TitleSpot";
    TitleSpot(Ui &ui, ControlId bar, ControlId title) : Is(ui, LayoutKind::place), title(title), bar_(bar) {}
    const ControlId title;

    bool on_event(const ControlEvent &e) override {
        if (e.kind == ControlEventKind::enter) {
            MenuBar *bar = widget_at<MenuBar>(ui(), bar_);
            MenuTitle *t = widget_at<MenuTitle>(ui(), title);
            if (bar && t && state_of(ui()).moved(e) && bar->opened() != t) bar->open_title(*t);
            return true;
        }
        if (e.kind != ControlEventKind::down) return false;
        if (Widget *layer = parent()) layer->as<Layer>()->close();
        return true;
    }
    void paint(Painter &) override {}

private:
    ControlId bar_;
};

/* The open menu of a MenuBar, with the bar's titles still in reach. */
class MenuLayer : public Is<MenuLayer, Layer> {
public:
    static constexpr const char *type = "MenuLayer";
    MenuLayer(Ui &ui, ControlId bar) : Is(ui), bar_(bar) {}

    void place(Rect content) override {
        Layer::place(content);
        for (Widget *w : children())
            if (TitleSpot *spot = w->as<TitleSpot>())
                if (const Control *title = ui().tree().get(spot->title))
                    ui().tree().place(spot->control(), title->window_rect());
    }
    bool on_event(const ControlEvent &e) override {
        if (Layer::on_event(e)) return true;
        if (e.kind != ControlEventKind::key || (e.key != Key::left && e.key != Key::right)) return false;
        if (MenuBar *bar = widget_at<MenuBar>(ui(), bar_)) bar->open_next(e.key == Key::right ? 1 : -1);
        return true;
    }

private:
    ControlId bar_;
};

}  // namespace

MenuBar::MenuBar(Ui &ui) : Is(ui, FlexOptions{.gap = 0.0f}) {
    set_type("MenuBar");
    control().set_takes_pointer(true);
}

MenuTitle &MenuBar::add_menu(std::string_view text, Menu menu, std::function<void()> on_open) {
    MenuTitle &title = add<MenuTitle>(*this, text, std::move(menu));
    title.on_open = std::move(on_open);
    listen(title, title.items);
    return title;
}

void MenuBar::listen(const MenuTitle &title, const Menu &items) {
    for (const MenuItemRef &item : items) {
        if (item->items) {
            listen(title, *item->items);
        } else if (Shortcut keys; !item->shortcut.empty() && parse_shortcut(item->shortcut, keys)) {
            if (const ShortcutId id = ui().router().shortcuts().add(keys, *this))
                listeners_.push_back({id, title.id(), item});
        }
    }
}

bool MenuBar::shortcut(ShortcutId id, const Shortcut &, WindowId window) {
    if (!alive() || ui().router().window_of(control()) != window) return false;
    const auto at = std::find_if(listeners_.begin(), listeners_.end(), [id](const Listener &l) { return l.id == id; });
    if (at == listeners_.end()) return false;
    const MenuItemRef item = at->item;
    if (MenuTitle *title = widget_at<MenuTitle>(ui(), at->title)) call(title->on_open);
    item->run();
    return true;
}

void MenuBar::gone() {
    for (const Listener &l : listeners_) ui().router().shortcuts().remove(l.id);
    listeners_.clear();
}

Vector<MenuTitle *> MenuBar::titles() const {
    Vector<MenuTitle *> out;
    for (Widget *w : children())
        if (MenuTitle *title = w->as<MenuTitle>()) out.push_back(title);
    return out;
}
MenuTitle *MenuBar::opened() const noexcept { return widget_at<MenuTitle>(ui(), opened_); }
Layer *MenuBar::menu() const noexcept { return widget_at<Layer>(ui(), layer_); }

MenuItemRef MenuBar::item(std::string_view path) const noexcept {
    for (const MenuTitle *title : titles()) {
        if (!path.starts_with(title->text()) || path.substr(title->text().size(), 1) != "/") continue;
        if (MenuItemRef found = find_item(title->items, path.substr(title->text().size() + 1))) return found;
    }
    return nullptr;
}

void MenuBar::open_title(MenuTitle &title) {
    Ui &u = ui();
    if (Layer *old = menu()) old->close();
    if (!alive() || !title.alive()) return;
    call(title.on_open);
    if (!alive() || !title.alive()) return;
    const WindowId window = u.router().window_of(control()).value_or(0);
    MenuLayer &layer = make<MenuLayer>(u, id());
    layer.on_closed = [&u, bar = id()] {
        if (MenuBar *b = widget_at<MenuBar>(u, bar)) b->closed();
    };
    for (const MenuTitle *t : titles()) layer.add<TitleSpot>(id(), t->id());
    const auto r = finlet::as<basic::Rect>(title->window_rect());
    MenuPanel &panel = make<MenuPanel>(u, layer, title.items);
    layer.open(window);
    layer.put(panel, rect(r.x, r.y, 0.0f, r.h));
    layer.turn_to(panel);
    layer_ = layer.id();
    opened_ = title.id();
    title.set_state("checked", true);
}

void MenuBar::open_next(int by) {
    const Vector<MenuTitle *> all = titles();
    const auto n = static_cast<int>(all.size());
    for (int i = 0; i < n; ++i)
        if (all[static_cast<std::size_t>(i)] == opened())
            return open_title(*all[static_cast<std::size_t>(((i + by) % n + n) % n)]);
}

void MenuBar::closed() {
    if (MenuTitle *title = opened()) title->set_state("checked", false);
    opened_ = {};
    layer_ = {};
}

void MenuBar::describe(Fields &f) {
    const Vector<MenuTitle *> all = titles();
    f.objects("menus", all.size(), [this, &all](std::size_t i, Fields &one) {
        std::string text;
        Menu items;
        if (!one.reading()) {
            text = all[i]->text();
            items = all[i]->items;
        }
        one.text("text", text);
        menu_fields(one, "items", items);
        if (one.reading()) add_menu(text, std::move(items));
    });
}

// ---- Dropdown ----

Dropdown::Dropdown(Ui &ui, Vector<std::string> options, int selected, std::function<void(int)> changed)
    : Is(ui, LayoutKind::place, "Dropdown"), on_change(std::move(changed)), options_(std::move(options)),
      selected_(selected) {
    control().set_focusable(true);
}
void Dropdown::set_options(Vector<std::string> options) {
    options_ = std::move(options);
    mark();
}
void Dropdown::cut_options(std::size_t first) {
    if (first < options_.size()) options_.resize(first);
    mark();
}
void Dropdown::add_option(std::string_view text) {
    options_.emplace_back(text);
    mark();
}
std::string_view Dropdown::value() const noexcept {
    if (!typed_.empty()) return typed_;
    if (selected_ < 0 || static_cast<std::size_t>(selected_) >= options_.size()) return {};
    return options_[static_cast<std::size_t>(selected_)];
}
void Dropdown::choose(int i) {
    if (i == selected_ || i < 0 || static_cast<std::size_t>(i) >= options_.size()) return;
    set_selected(i);
    call(on_change, i);
}
Vec2 Dropdown::measure(std::optional<float>) {
    const TextBox how = look();
    float w = 0.0f;
    for (const std::string &o : options_) w = std::max(w, ui().fonts().width(how.font, how.size, o));
    return vec2(w + how.size * 1.5f, line_height(how));
}
void Dropdown::open() {
    Ui &u = ui();
    Menu items;
    for (std::size_t i = 0; i < options_.size(); ++i) {
        const int at = static_cast<int>(i);
        MenuItemRef item = menu_item(options_[i], [&u, box = id(), at] {
            if (Dropdown *d = widget_at<Dropdown>(u, box)) d->choose(at);
        });
        item->literal = true;
        item->checked = at == selected_;
        items.push_back(std::move(item));
    }
    const auto r = finlet::as<basic::Rect>(control().window_rect());
    Layer &layer = open_menu(u, items, u.router().window_of(control()).value_or(0), rect(r.x, r.y, r.w, r.h + 2.0f));
    Widget *popup = layer.depth() > 0 ? layer.popup(0) : nullptr;
    if (MenuPanel *panel = popup ? popup->as<MenuPanel>() : nullptr)
        if (selected_ >= 0 && static_cast<std::size_t>(selected_) < panel->lines().size())
            panel->point(*panel->lines()[static_cast<std::size_t>(selected_)]);
}
bool Dropdown::on_event(const ControlEvent &e) {
    const bool press = e.kind == ControlEventKind::down && e.button == PointerButton::left;
    if (press || e.kind == ControlEventKind::confirm) {
        state_of(ui()).key_time = e.time;    // (what is chosen stays marked until the pointer moves)
        open();
        return true;
    }
    if (e.kind == ControlEventKind::key && (e.key == Key::up || e.key == Key::down)) {
        choose(selected_ + (e.key == Key::down ? 1 : -1));
        return true;
    }
    return e.kind == ControlEventKind::click || e.kind == ControlEventKind::up;
}
void Dropdown::paint(Painter &p) {
    Widget::paint(p);
    const basic::Rect in = inner();
    TextBox how = look();
    how.overflow = TextOverflow::ellipsis;
    const float s = how.size;
    p.text(value(), rect(in.x, in.y, std::max(in.w - s * 1.2f, 0.0f), in.h), how);
    const float x = in.x + in.w - s * 0.4f, y = in.y + in.h * 0.5f;
    const Vec2 points[] = {vec2(x - s * 0.3f, y - s * 0.15f), vec2(x + s * 0.3f, y - s * 0.15f), vec2(x, y + s * 0.2f)};
    p.fill_convex(points, color("background", how.color, "marker"));
}
void Dropdown::describe(Fields &f) {
    f.texts("options", options_);
    int chosen = selected_;
    f.whole("selected", chosen);
    if (chosen != selected_) set_selected(chosen);
    mark();
}

// ---- dialogs ----

Dialog::Dialog(Ui &ui, std::string_view title, std::function<void()> cancelled)
    : Is(ui, LayoutKind::panel, "Shade"), on_cancel(std::move(cancelled)),
      column_(&make<VBox>(ui, FlexOptions{.gap = 16.0f})), body_(&make<VBox>(ui, FlexOptions{.gap = 12.0f})),
      buttons_(&make<HBox>(ui, FlexOptions{.gap = 8.0f, .justify = Justify::end})) {
    Panel &box = make<Panel>(ui);
    give_type(box, "Dialog");
    set_title(title);
    column_->add_child(*body_);
    column_->add_child(*buttons_);
    column_->control().set_anchor(Anchor::full());
    box.add_child(*column_);
    Center &middle = add<Center>();
    middle->set_anchor(Anchor::full());
    middle.add_child(box);
    control().set_anchor(Anchor::full());
    control().set_modal(true);
    control().set_z(z_dialog);
}

void Dialog::set_title(std::string_view title) {
    title_ = title;
    if (heading_) heading_->control().set_visible(!title.empty());
    if (!heading_ && !title.empty()) {
        heading_ = &make<Label>(ui());
        give_type(*heading_, "Heading");
        column_->add_child(*heading_, 0);
    }
    if (heading_) heading_->set_text(title);
}
void Dialog::describe(Fields &f) {
    std::string title = title_;
    f.text("title", title);
    if (title != title_) set_title(title);
}

void Dialog::open(WindowId window) {
    const Control *focus = ui().router().focused(window);
    before_ = focus ? focus->id() : ControlId{};
    home_ = window;
    show(window);
    state_of(ui()).dialogs.push_back(id());
    ui().router().focus_next(window);
}
void Dialog::gone() {
    Vector<ControlId> &all = state_of(ui()).dialogs;
    if (auto at = find_id(all, id()); at != all.end()) all.erase(at);
}
void Dialog::cancel() {
    if (!alive()) return;
    close();
    call(on_cancel);
}
void Dialog::close() {
    if (!alive()) return;
    Ui &u = ui();
    const ControlId before = before_;
    if (!destroy()) return;
    if (Control *c = u.tree().get(before)) u.router().focus(*c);
}
Button &Dialog::add_button(std::string_view text, std::function<void()> action, bool primary) {
    Button &b = buttons_->add<Button>(text, [this, action = std::move(action)] {
        close();
        call(action);
    });
    if (primary) b->set_classes("primary");
    b->set_min_size(vec2(80.0f, 0.0f));
    return b;
}
bool Dialog::on_event(const ControlEvent &e) {
    if (e.kind == ControlEventKind::dismiss) {
        cancel();
        return true;
    }
    return e.kind == ControlEventKind::down;
}

Dialog &message(Ui &ui, std::string_view text, std::string_view title, const Vector<std::string> &buttons,
                std::function<void(int)> on_answer, WindowId window) {
    Dialog &d = make<Dialog>(ui, title, [on_answer] {
        if (on_answer) on_answer(-1);
    });
    Label &said = d.body().add<Label>(text);
    const float whole = as<basic::Vec2>(said.measure(std::nullopt)).x;
    said.set_wrap(true);
    said->set_min_size(vec2(std::min(whole + 1.0f, 320.0f), 0.0f));
    Button *last = nullptr;
    for (std::size_t i = 0; i < buttons.size(); ++i)
        last = &d.add_button(
            buttons[i],
            [on_answer, at = static_cast<int>(i)] {
                if (on_answer) on_answer(at);
            },
            i + 1 == buttons.size());
    d.open(window);
    if (last) ui.router().focus(last->control());
    return d;
}

// ---- toasts and tooltips ----

namespace {

/* The box of a toast or a tooltip, with its text. */
Panel &note(Ui &ui, std::string_view text) {
    Panel &box = make<Panel>(ui);
    give_type(box, "Tooltip");
    box->set_takes_pointer(false);
    box.add<Label>(text)->set_anchor(Anchor::full());
    return box;
}

class TipLayer : public Is<TipLayer, Layer> {
public:
    static constexpr const char *type = "TipLayer";
    explicit TipLayer(Ui &ui) : Is(ui) {
        control().set_modal(false);
        control().set_takes_pointer(false);
        control().set_focusable(false);
        control().set_z(z_tip);
    }
    using Layer::show_over;
};

}  // namespace

Widget &toast(Ui &ui, std::string_view text, double seconds, WindowId window) {
    Center &root = make<Center>(ui);
    root->set_anchor(Anchor{0.0f, 1.0f, 1.0f, 1.0f});
    root->set_z(z_toast);
    root->set_offset(edges(0.0f, -64.0f, 0.0f, -16.0f));
    root.add_child(note(ui, text));
    root.show(window);
    ui.after(seconds, [&ui, id = root.id()] {
        if (Control *c = ui.tree().get(id)) ui.tree().destroy(*c);
    });
    return root;
}

void set_tooltip(Ui &ui, Control &control, std::string_view text) {
    if (Widget *w = Widget::of(&control)) {
        w->tooltip = text;
        return;
    }
    auto &tips = state_of(ui).tips;
    if (text.empty()) tips.erase(control.id().index);
    else tips[control.id().index] = {control.id(), std::string(text)};
}

void PopupState::hide_tip() {
    if (tip_timer) ui.cancel_after(std::exchange(tip_timer, 0));
    if (Control *c = ui.tree().get(std::exchange(tip, ControlId{}))) ui.tree().destroy(*c);
}

void PopupState::show_tip() {
    tip_timer = 0;
    Control *owner = ui.tree().get(tip_owner);
    const std::string *text = owner ? tip_of(*owner) : nullptr;
    if (!text || (owner->states() & state::held)) return;
    const std::optional<WindowId> window = ui.router().window_of(*owner);
    if (!window) return;
    TipLayer &layer = make<TipLayer>(ui);
    Panel &box = note(ui, *text);
    const auto r = finlet::as<basic::Rect>(owner->window_rect());
    layer.show_over(*window);
    layer.put(box, rect(r.x, r.y, 0.0f, r.h + 6.0f));
    tip = layer.id();
}

/* Before each frame: the tooltip of what is under the mouse, after a moment. */
void PopupState::frame() {
    Control *c = ui.router().hovered();
    while (c && !tip_of(*c)) c = c->parent();
    if (c && (c->states() & state::held)) hide_tip();
    const ControlId now = c ? c->id() : ControlId{};
    if (now == tip_owner) return;
    const bool quick = ui.tree().get(tip) != nullptr;
    hide_tip();
    tip_owner = now;
    if (c) tip_timer = ui.after(quick ? 0.1 : 0.5, [this] { show_tip(); });
}

}  // namespace finlet
