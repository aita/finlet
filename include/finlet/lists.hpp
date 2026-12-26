/*
 * Rows, of which only the ones in view are drawn: ListView and TreeView.
 */
#ifndef FINLET_LISTS_HPP
#define FINLET_LISTS_HPP

#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "finlet/widgets.hpp"

namespace finlet {

class ListView;

/* All the rows of a ListView, as high as they are together. */
class ListRows : public Is<ListRows, Widget> {
public:
    static constexpr const char *type = "Rows";
    explicit ListRows(Ui &ui);
    Vec2 measure(std::optional<float> width) override;
    bool wraps() const override;
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;

private:
    ListView *view() const noexcept;
};

/* Rows of text to choose from. For more than text, override `count` and `draw_row`.

   With `wrap` each row is as high as it needs: a text goes on in more lines, and a view of its own tells
   by `height_of`. It is asked once for each row, and again only when the width or the font changes, or by
   `refresh`; `refresh(n)` keeps those before the row `n`, for rows that come at the end.

   `on_select` hears that the choice changed; `on_activate` a double click or Enter, on a row.
   With `on_move` the user may drag a row to another place: it gets where from and where to. */
class ListView : public Is<ListView, Scroll> {
public:
    static constexpr const char *type = "ListView";
    explicit ListView(Ui &ui, Vector<std::string> items = {}, float row_height = 24.0f);

    std::function<void(int)> on_select, on_activate;
    std::function<void(int, int)> on_move;
    std::function<void(int)> on_pick;    // a click on a row, chosen or not
    Vector<std::string> items;           // (`refresh` after a change)
    float row_height;                    // (the same) with `wrap`: of one line
    bool wrap = false;                   // (the same)
    bool follow = false;                 // while the end shows, it stays there when rows come: a log
    bool multiple = false;

    /* (Not to be asked for once the program destroyed it, with `clear` too.) */
    ListRows &rows() const noexcept;
    virtual int count() const { return static_cast<int>(items.size()); }
    /* Draws row `i` in its rectangle; `states`: "selected" and "current". */
    virtual void draw_row(Painter &p, int i, Rect r, StateMask states);
    /* The least width that a row needs. */
    virtual float row_width() const { return 0.0f; }
    /* With `wrap`: how high row `i` is in this width. */
    virtual float height_of(int i, float width) const;

    /* Where a row is, in the space of `rows`. (With `wrap`: as of the last layout.) */
    float row_top(int i) const noexcept;
    float row_bottom(int i) const noexcept { return row_top(i + 1); }
    /* The row at a height: -1 above the first, `count` or more under the last. */
    int row_at(float y) const noexcept;

    /* The rows changed, from `first` on. */
    virtual void refresh(int first = 0);
    /* The chosen rows, in order. */
    const Vector<int> &selection() const noexcept { return selection_; }
    bool is_selected(int i) const noexcept;
    /* The first chosen row; -1: none. */
    int selected() const noexcept { return selection_.empty() ? -1 : selection_.front(); }
    /* The program's: `on_select` does not hear it. */
    void set_selected(int i);
    /* The same for several, and the row that the keys go on from. */
    void set_selection(Vector<int> rows, int current);
    /* The row that the keys go on from; -1: none. */
    int current() const noexcept { return current_; }
    /* As the user does it: `keep` the others (Ctrl), or `extend` to it (Shift). */
    void choose(int i, bool keep = false, bool extend = false);
    void reveal_row(int i);
    virtual void activate(int i);
    /* In `on_activate`, by a double click: where in the row it was; else below 0. */
    float clicked_x() const noexcept { return clicked_x_; }
    /* As a key does: "up", "down", "page_up", "page_down", "home", "end". */
    bool step(Key key, bool extend = false);

    bool on_event(const ControlEvent &e) override;
    void describe(Fields &f) override;

protected:
    virtual void press_row(int i, float x, const ControlEvent &e);
    /* How high a text is in a row, in this width. */
    float text_height(std::string_view text, float width) const;
    bool skip_activate_ = false;    // the press did something of its own: a second click is no double one

private:
    friend class ListRows;
    bool rows_event(const ControlEvent &e);
    float measure_rows(float width);

    /* Where the rows end, for one width and font. Two of them: a layout asks with and without room for a bar. */
    struct Heights {
        float width = -1.0f, size = 0.0f;
        FontId font = 0;
        Vector<double> ends;
    };
    Heights heights_[2];    // the first is the one that was asked for last

    ControlId rows_;
    Vector<int> selection_;    // in order
    int current_ = -1;
    int drop_at_ = -1;
    int mark_ = -1;            // where a selection by Shift begins
    int dragged_ = -1;
    float clicked_x_ = -1.0f;
};

struct TreeNode;
using TreeNodeRef = std::shared_ptr<TreeNode>;

/* A row of a TreeView, with the ones under it. `data` is the program's. */
struct TreeNode {
    std::string text;
    Vector<TreeNodeRef> children;
    bool open = false;
    std::shared_ptr<void> data;
};
TreeNodeRef tree_node(std::string_view text, Vector<TreeNodeRef> children = {}, bool open = false);

/* Rows that open to show the ones under them. */
class TreeView : public Is<TreeView, ListView> {
public:
    static constexpr const char *type = "TreeView";
    explicit TreeView(Ui &ui, Vector<TreeNodeRef> nodes = {}, float row_height = 24.0f);

    Vector<TreeNodeRef> nodes;    // (`refresh` after a change)
    std::function<void(const TreeNodeRef &)> on_open;    // the user opened or closed one

    /* The ones that show, a row each. */
    const Vector<TreeNodeRef> &shown_nodes() const noexcept { return shown_; }
    int depth(int i) const noexcept { return depths_[static_cast<std::size_t>(i)]; }
    int count() const override { return static_cast<int>(shown_.size()); }
    /* The nodes changed, or were opened or closed. The chosen node stays chosen. */
    void refresh(int first = 0) override;
    TreeNodeRef selected_node() const;
    void set_selected_node(const TreeNodeRef &node);
    void set_open(const TreeNodeRef &node, bool on);
    void activate(int i) override;

    void draw_row(Painter &p, int i, Rect r, StateMask states) override;
    float height_of(int i, float width) const override;
    bool on_event(const ControlEvent &e) override;
    void describe(Fields &f) override;

protected:
    void press_row(int i, float x, const ControlEvent &e) override;

private:
    void toggle(const TreeNodeRef &node);
    void collect(const Vector<TreeNodeRef> &nodes, int depth);
    float indent() const { return number("indent", 16.0f); }

    Vector<TreeNodeRef> shown_;
    Vector<int> depths_;
};

}  // namespace finlet

#endif
