/*
 * Containers that the user works: Split, with lines that move, and Tabs; Collapsing, which opens
 * and closes; InnerWindow; and ZoomView. See widget.hpp for how a widget is made and how long it
 * lives.
 */
#ifndef FINLET_PANES_HPP
#define FINLET_PANES_HPP

#include <functional>
#include <string>
#include <string_view>

#include "finlet/widgets.hpp"

namespace finlet {

// ---- side by side ----

class Split;

/* The line between two panes of a Split. */
class Divider : public Is<Divider, Widget> {
public:
    static constexpr const char *type = "Divider";
    explicit Divider(Ui &ui, Direction direction = Direction::row, std::size_t index = 0);
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;

private:
    std::size_t index_;
    float grab_ = 0.0f;
};

/* A thin line along the middle, thicker under the pointer. */
void draw_divider(Painter &p, const Control &of, bool upright);

/* Panes side by side (a row) or one above the other (a column), by their weights: a pane of
   weight 0 keeps its own size, and the others share the rest. */
class Split : public Is<Split, Widget> {
public:
    static constexpr const char *type = "Split";
    explicit Split(Ui &ui, Direction direction = Direction::row);

    std::function<void()> on_change;    // the user moved a line
    Direction direction() const noexcept { return direction_; }
    /* `size`: of a pane of weight 0; below 0: as it needs. False as add_child. */
    bool add_pane(Control &pane, double weight = 1.0, double size = -1.0);
    bool add_pane(Widget &pane, double weight = 1.0, double size = -1.0) {
        return pane.alive() && add_pane(pane.control(), weight, size);
    }
    Vector<Widget *> panes() const;
    Vector<double> weights() const;
    /* The size that was given, or that the user made. */
    Vector<double> sizes() const;
    /* Another weight and size for one. False: there is no such pane. */
    bool set_pane(std::size_t index, double weight, double size = -1.0);
    /* What each pane got at the last layout. */
    const Vector<float> &shown_sizes() const noexcept { return shown_; }
    /* Moves the line after pane `index`, as the user does it. */
    void drag(std::size_t index, float by);

    Vec2 measure(std::optional<float> width) override;
    void place(Rect content) override;
    void describe(Fields &f) override;

private:
    struct Pane {
        ControlId id;
        double weight = 1.0;
        double size = -1.0;
    };
    /* The control, while it is in here. */
    Control *inside(ControlId id) const noexcept;
    /* Forgets the panes that the program destroyed, and the lines that are then too many. */
    void prune();

    Direction direction_;
    Vector<Pane> panes_;
    Vector<ControlId> dividers_;
    Vector<float> shown_;
};

// ---- tabs ----

/* What a tab shows. `on_close`, when it is given, gives the tab a cross. */
class TabPage : public Is<TabPage, Widget> {
public:
    static constexpr const char *type = "TabPage";
    explicit TabPage(Ui &ui, std::string_view title = {}, Widget *content = nullptr, std::function<void()> on_close = {});
    std::string title;
    std::function<void()> on_close;
    void describe(Fields &f) override;
};

/* The x and the width of a tab. */
struct TabSpot {
    float x = 0.0f, width = 0.0f;
};
/* The tabs of the pages in a strip `room` wide. */
Vector<TabSpot> tab_spots(const Fonts &fonts, const TextBox &look, const Vector<TabPage *> &pages, float room);
/* The tab there; -1: none. */
int tab_at(const Vector<TabSpot> &spots, float x) noexcept;
/* The strip `top` high along the top of a widget, with a tab for each page. */
void draw_tabs(Painter &p, const Control &of, const Vector<TabPage *> &pages, const Vector<TabSpot> &spots, int selected,
               float top);

/* Pages, one shown at a time, by the tabs on top. */
class Tabs : public Is<Tabs, Widget> {
public:
    static constexpr const char *type = "Tabs";
    explicit Tabs(Ui &ui, std::function<void(int)> on_change = {});

    std::function<void(int)> on_change;
    Vector<TabPage *> pages() const;
    /* Before the page at `index`; below 0: last. False as add_child. */
    bool add_page(TabPage &page, int index = -1);
    /* Takes a page out, and destroys it. */
    void remove_page(TabPage &page);
    int selected() const noexcept { return selected_; }
    void set_selected(int index);
    /* The one that is shown, or null. */
    TabPage *page() const;
    /* As the user does it. */
    void choose(int index);
    Vector<TabSpot> tab_places() const;

    Vec2 measure(std::optional<float> width) override;
    void place(Rect content) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void describe(Fields &f) override;

private:
    void show_selected();
    int selected_ = 0;
};

// ---- what opens and closes ----

/* The line that opens and closes a Collapsing. */
class CollapsingHeader : public Is<CollapsingHeader, Widget> {
public:
    static constexpr const char *type = "CollapsingHeader";
    explicit CollapsingHeader(Ui &ui, std::string_view text = {});
    std::string text;
    Vec2 measure(std::optional<float> width) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
};

/* A heading that shows and hides what is in `body()`. */
class Collapsing : public Is<Collapsing, VBox> {
public:
    static constexpr const char *type = "Collapsing";
    explicit Collapsing(Ui &ui, std::string_view text = {}, bool open = false, std::function<void(bool)> on_change = {});

    std::function<void(bool)> on_change;
    /* (Not to be asked for once the program destroyed them, with `clear` too.) */
    CollapsingHeader &header() const noexcept;
    VBox &body() const noexcept;
    const std::string &text() const noexcept { return text_; }
    void set_text(std::string_view text);
    bool is_open() const noexcept { return open_; }
    void set_open(bool on);
    /* As the user does it. */
    void toggle();

    void describe(Fields &f) override;

private:
    ControlId header_, body_;
    std::string text_;
    bool open_;
};

// ---- a window inside a window ----

class InnerWindow;

/* A side or a corner of an InnerWindow, which resizes it: `dx` and `dy` say which way. */
class InnerEdge : public Is<InnerEdge, Widget> {
public:
    static constexpr const char *type = "InnerEdge";
    explicit InnerEdge(Ui &ui, int dx = 1, int dy = 1);
    const int dx, dy;
    bool on_event(const ControlEvent &e) override;

private:
    basic::Vec2 grab_;
};

/* A button of an InnerWindow's title bar, as high as that: it closes or folds the window. */
class FrameButton : public Is<FrameButton, Widget> {
public:
    static constexpr const char *type = "FrameButton";
    explicit FrameButton(Ui &ui, bool closes = false);
    const bool closes;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
};

struct InnerWindowOptions {
    float x = 20.0f, y = 20.0f;
    float width = 0.0f, height = 0.0f;    // 0: what the body needs
    bool resizable = true, collapsible = true;
};

/* A window inside a window, in a frame like the system's: the user moves it by its title,
   resizes it at its sides, folds it to the title and closes it. Put it into a Panel or a root.
   It stays inside that control, also when that gets smaller.

   With `on_close` it has a button for that, which calls it; the program closes it with `destroy`,
   or hides it. */
class InnerWindow : public Is<InnerWindow, Widget> {
public:
    static constexpr const char *type = "InnerWindow";
    explicit InnerWindow(Ui &ui, std::string_view title = {}, const InnerWindowOptions &options = {});

    std::function<void()> on_close;    // (set before it is laid out)
    const std::string &title() const noexcept { return title_; }
    void set_title(std::string_view title);
    /* (Not to be asked for once the program destroyed it, with `clear` too.) */
    VBox &body() const noexcept;
    /* One thing that fills the body. */
    void set_content(Widget &content);
    bool resizable() const noexcept { return !edges_.empty(); }
    void set_resizable(bool on);
    bool collapsible() const noexcept { return collapsible_; }
    void set_collapsible(bool on);
    bool folded() const noexcept { return folded_; }
    /* Leaves only the title, or shows all again. */
    void fold(bool on);
    /* Over the others. */
    void bring_to_front();
    /* Moves a side (`dx`, `dy`: -1, 0 or 1), and leaves the one across from it. */
    void pull(int dx, int dy, float by_x, float by_y);

    float bar_height() const { return number("tab_height", 28.0f); }
    /* The button in the corner. */
    const FrameButton *last_button() const noexcept;
    /* That of the front window, or of one behind. */
    Color title_color() const;

    Vec2 measure(std::optional<float> width) override;
    void place(Rect content) override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;
    void gone() override;
    void describe(Fields &f) override;

private:
    int front_z() const noexcept;
    int next_front();
    float buttons_width() const;
    basic::Vec2 inside(float x, float y) const;

    std::string title_;
    ControlId body_;
    ControlId buttons_[2];    // folds, closes
    Vector<ControlId> edges_;
    InnerWindow *next_ = nullptr;     // all there are, the oldest first
    float height_;                    // before it was folded
    basic::Vec2 grab_;
    bool collapsible_, folded_ = false;
    bool moving_ = false, moved_ = false;    // (then its click is none)
    bool put_back_ = false;
};

// ---- bigger and smaller ----

/* Shows a widget bigger or smaller: the wheel zooms, and a drag beside its widgets, or with the
   middle button, moves it. */
class ZoomView : public Is<ZoomView, Widget> {
public:
    static constexpr const char *type = "ZoomView";
    explicit ZoomView(Ui &ui, Widget *content = nullptr, double zoom = 1.0, double least = 0.1, double most = 8.0);

    double least, most;
    double zoom() const noexcept { return zoom_; }
    /* Where the content's corner is. */
    double view_x() const noexcept { return view_x_; }
    double view_y() const noexcept { return view_y_; }
    Widget *content() const { return Widget::of(shown()); }
    /* In place of what is in it, which is destroyed. */
    void set_content(Control &content);
    void set_content(Widget &content) { set_content(content.control()); }
    void move_view(double x, double y);
    /* Another zoom; what is at a place of the view stays there. */
    void zoom_at(double zoom, double x, double y);

    void place(Rect content) override;
    bool on_event(const ControlEvent &e) override;
    void describe(Fields &f) override;

private:
    Control *shown() const noexcept;
    void moved();
    double zoom_, view_x_ = 0.0, view_y_ = 0.0;
    basic::Vec2 last_;
    bool panning_ = false;
};

}  // namespace finlet

#endif
