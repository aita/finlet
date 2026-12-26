/*
 * What shows over the rest: menus, dropdowns, dialogs, tooltips and toasts.
 *
 * Each lives inside its window, in a root control over the others. A menu's and a dialog's root
 * is modal: nothing behind it gets input until it closes. A menu or a tooltip that would not fit
 * into the window gets one of its own, where the platform has such windows; the root stays, and
 * gives it the keys.
 *
 * A widget's `tooltip` shows by itself after the mouse rested on it.
 */
#ifndef FINLET_POPUPS_HPP
#define FINLET_POPUPS_HPP

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "finlet/shortcut.hpp"
#include "finlet/widgets.hpp"

namespace finlet {

// ---- menus ----

struct MenuItem;
/* Items are shared: a program keeps one to check or disable it later. */
using MenuItemRef = std::shared_ptr<MenuItem>;
using Menu = Vector<MenuItemRef>;

/* A line of a menu: text and what it does; with `items`, a menu of its own. "-" is a line
   between items. */
struct MenuItem {
    std::string text;
    std::function<void()> on_press;
    std::string shortcut;    // "ctrl+s": it works while the item is in a MenuBar
    bool checked = false, enabled = true;
    bool literal = false;    // the text is only a text, also when it is "-"
    std::optional<Menu> items;
    /* Before it shows or runs: to set what is checked and enabled. */
    std::function<void(MenuItem &)> on_refresh;

    bool is_separator() const noexcept { return !literal && text == "-"; }
    void refresh() {
        if (on_refresh) on_refresh(*this);
    }
    /* Does it, as the user would. False: it is not enabled. */
    bool run();
};

MenuItemRef menu_item(std::string_view text, std::function<void()> on_press = {}, std::string_view shortcut = {});
MenuItemRef submenu(std::string_view text, Menu items);
MenuItemRef separator();
/* The item that texts lead to ("File/Save"), or null. */
MenuItemRef find_item(const Menu &menu, std::string_view path) noexcept;
/* Keys such as "ctrl+shift+z" as a menu shows them. */
std::string shortcut_text(std::string_view keys);

class MenuPanel;

/* A modal root over a window, that places popups; a press beside them closes it. */
class Layer : public Is<Layer, Widget> {
public:
    static constexpr const char *type = "Layer";
    explicit Layer(Ui &ui, std::function<void()> on_closed = {});

    std::function<void()> on_closed;
    bool inside_only = false;    // no popup gets a window of its own (which would not get what is typed)

    /* Shows it. Then `put` the popups. */
    void open(WindowId window = 0);
    /* A popup below a rectangle of the window, or beside it (a submenu), where there is room. */
    void put(Control &popup, Rect anchor, bool beside = false);
    void put(Widget &popup, Rect anchor, bool beside = false) { put(popup.control(), anchor, beside); }
    void close();

    /* The window it was opened in. */
    WindowId home() const noexcept { return home_; }
    /* How many popups are open; one of them; the window of its own that it has, or 0; and where
       that is, in the layer's window. */
    std::size_t depth() const noexcept { return popups_.size(); }
    Control *popup_control(std::size_t i) const noexcept;
    Widget *popup(std::size_t i) const noexcept { return Widget::of(popup_control(i)); }
    WindowId popup_window(std::size_t i) const noexcept { return popups_[i].window; }
    Vec2 popup_place(std::size_t i) const noexcept { return finlet::as<Vec2>(popups_[i].place); }
    /* Closes the popups after the first `count`. */
    void cut(std::size_t count);
    /* Where something in a popup is, in the layer's window. */
    Rect place_of(std::size_t level, const Widget &inside) const noexcept;
    /* The menu that gets the keys, and giving them to one. */
    MenuPanel *active() const noexcept;
    void turn_to(MenuPanel &panel);

    void place(Rect content) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &) override {}
    void gone() override;
    void describe(Fields &f) override;

protected:
    /* `open` without the focus. */
    void show_over(WindowId window);

private:
    friend struct PopupState;
    struct Popup {
        ControlId widget;
        basic::Rect anchor;
        bool beside = false;
        WindowId window = 0;
        basic::Vec2 place;
    };
    basic::Vec2 wanted(Control &popup) const;
    Vector<Popup> popups_;
    ControlId active_, before_;
    WindowId home_ = 0;
};

/* An item, as it is shown. */
class MenuLine : public Is<MenuLine, Widget> {
public:
    static constexpr const char *type = "MenuLine";
    MenuLine(Ui &ui, MenuPanel &menu, MenuItemRef item);

    const MenuItemRef &item() const noexcept { return item_; }

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;

private:
    MenuPanel &menu_;
    MenuItemRef item_;
};

/* A menu that is open. It scrolls when the window is too low. */
class MenuPanel : public Is<MenuPanel, Widget> {
public:
    static constexpr const char *type = "MenuPanel";
    MenuPanel(Ui &ui, Layer &layer, const Menu &items, std::size_t level = 0);

    /* Its items' lines, without the separators. */
    const Vector<MenuLine *> &lines() const noexcept { return lines_; }
    MenuLine *current() const noexcept { return current_; }
    /* Its size with all its lines. (A Scroll asks for nothing where it can scroll.) */
    Vec2 wanted();
    /* Makes an item the current one; one with items opens them. */
    void point(MenuLine &line, bool open_it = true);
    /* As the user does it. */
    void choose(MenuLine &line);
    /* To the next enabled item (-1: the one before). */
    void step(int by);

    bool on_event(const ControlEvent &e) override;

private:
    void open_items(MenuLine &line);
    Layer &layer_;
    std::size_t level_;
    Scroll *view_;
    VBox *column_;
    Vector<MenuLine *> lines_;
    MenuLine *current_ = nullptr;
};

/* Opens a menu below a rectangle of a window. */
Layer &open_menu(Ui &ui, const Menu &items, WindowId window, Rect below, std::function<void()> on_closed = {});
/* A context menu, at a point of a widget: popup_menu(*this, items, e.pos). */
Layer &popup_menu(Widget &owner, const Menu &items, Vec2 at = vec2(0.0f, 0.0f), std::function<void()> on_closed = {});

/* A button that opens a menu. */
class MenuButton : public Is<MenuButton, Button> {
public:
    static constexpr const char *type = "MenuButton";
    explicit MenuButton(Ui &ui, std::string_view text = {}, Menu items = {});
    Menu items;
    /* The item that texts lead to, or null. */
    MenuItemRef item(std::string_view path) const noexcept { return find_item(items, path); }

    void press() override;
    Vec2 measure(std::optional<float> width) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;
};

class MenuBar;

/* A word in a MenuBar. */
class MenuTitle : public Is<MenuTitle, Widget> {
public:
    static constexpr const char *type = "MenuTitle";
    MenuTitle(Ui &ui, MenuBar &bar, std::string_view text, Menu items);

    const std::string &text() const noexcept { return text_; }
    Menu items;
    /* Before it opens: to set what is checked and enabled. */
    std::function<void()> on_open;

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;

private:
    ControlId bar_;
    std::string text_;
};

/* The menus along the top of a window. Its items' shortcuts work while it is there: those of
   the items that it has when their menu is added. */
class MenuBar : public Is<MenuBar, HBox>, public ShortcutDelegate {
public:
    static constexpr const char *type = "MenuBar";
    explicit MenuBar(Ui &ui);

    MenuTitle &add_menu(std::string_view text, Menu items, std::function<void()> on_open = {});
    Vector<MenuTitle *> titles() const;
    /* The title whose menu is open, and that menu's layer; or null. */
    MenuTitle *opened() const noexcept;
    Layer *menu() const noexcept;
    void open_title(MenuTitle &title);
    void open_next(int by);
    /* The item that texts lead to ("File/Save"), or null. */
    MenuItemRef item(std::string_view path) const noexcept;

    bool shortcut(ShortcutId id, const Shortcut &shortcut, WindowId window) override;
    void gone() override;
    void describe(Fields &f) override;

private:
    struct Listener {
        ShortcutId id = 0;
        ControlId title;
        MenuItemRef item;
    };
    void listen(const MenuTitle &title, const Menu &items);
    void closed();
    Vector<Listener> listeners_;
    ControlId opened_, layer_;
};

/* One of several, chosen from a list that opens. */
class Dropdown : public Is<Dropdown, Widget> {
public:
    static constexpr const char *type = "Dropdown";
    explicit Dropdown(Ui &ui, Vector<std::string> options = {}, int selected = 0, std::function<void(int)> on_change = {});

    std::function<void(int)> on_change;
    const Vector<std::string> &options() const noexcept { return options_; }
    void set_options(Vector<std::string> options);
    /* The same in steps: takes out those from the place `first` on; puts one last. */
    void cut_options(std::size_t first);
    void add_option(std::string_view text);
    /* Which is chosen; -1: none. */
    int selected() const noexcept { return selected_; }
    void set_selected(int i) {
        selected_ = i;
        typed_.clear();
    }
    /* The text of what is chosen, or typed. */
    std::string_view value() const noexcept;
    /* As the user does it. */
    void choose(int i);
    virtual void open();

    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

protected:
    std::string typed_;    // a text that is none of them, where one may be entered

private:
    Vector<std::string> options_;
    int selected_;
};

// ---- dialogs ----

/* A box over the window, with the rest shaded until `close`. What it shows goes into `body`,
   its buttons into `buttons`. */
class Dialog : public Is<Dialog, Widget> {
public:
    static constexpr const char *type = "Dialog";
    explicit Dialog(Ui &ui, std::string_view title = {}, std::function<void()> on_cancel = {});

    std::function<void()> on_cancel;
    void set_title(std::string_view title);
    VBox &body() const noexcept { return *body_; }
    HBox &buttons() const noexcept { return *buttons_; }
    void open(WindowId window = 0);
    /* Closes it as Escape does. */
    void cancel();
    void close();
    /* A button that closes the dialog, then does something. */
    Button &add_button(std::string_view text, std::function<void()> action = {}, bool primary = false);
    WindowId home() const noexcept { return home_; }

    bool on_event(const ControlEvent &e) override;
    void gone() override;
    void describe(Fields &f) override;

private:
    std::string title_;
    VBox *column_, *body_;
    HBox *buttons_;
    Label *heading_ = nullptr;
    ControlId before_;
    WindowId home_ = 0;
};

/* Says or asks something. `on_answer` gets the button's place, or -1 for Escape, or when the
   window is closed. */
Dialog &message(Ui &ui, std::string_view text, std::string_view title = {}, const Vector<std::string> &buttons = {"OK"},
                std::function<void(int)> on_answer = {}, WindowId window = 0);

// ---- toasts and tooltips ----

/* The tooltip of any control, also of one that is no Widget; "": none. */
void set_tooltip(Ui &ui, Control &control, std::string_view text);

/* A line at the bottom of the window that goes by itself. */
Widget &toast(Ui &ui, std::string_view text, double seconds = 2.5, WindowId window = 0);

}  // namespace finlet

#endif
