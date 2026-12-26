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
    bool on_event(const ControlEvent &e) override;
    void paint(Painter &p) override;

private:
    ListView *view() const noexcept;
};

/* Rows of text to choose from. For more than text, override `count` and `draw_row`.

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
    float row_height;                    // (the same)
    bool multiple = false;

    /* (Not to be asked for once the program destroyed it, with `clear` too.) */
    ListRows &rows() const noexcept;
    virtual int count() const { return static_cast<int>(items.size()); }
    /* Draws row `i` in its rectangle; `states`: "selected" and "current". */
    virtual void draw_row(Painter &p, int i, Rect r, StateMask states);
    /* The least width that a row needs. */
    virtual float row_width() const { return 0.0f; }

    /* The rows changed. */
    virtual void refresh();
    /* The chosen rows, in order. */
    const Vector<int> &selection() const noexcept { return selection_; }
    bool is_selected(int i) const noexcept;
    /* The first chosen row; -1: none. */
    int selected() const noexcept { return selection_.empty() ? -1 : selection_.front(); }
    /* The program's: `on_select` does not hear it. */
    void set_selected(int i);
    /* The row that the keys go on from; -1: none. */
    int current() const noexcept { return current_; }
    /* As the user does it: `keep` the others (Ctrl), or `extend` to it (Shift). */
    void choose(int i, bool keep = false, bool extend = false);
    void reveal_row(int i);
    virtual void activate(int i);

    bool on_event(const ControlEvent &e) override;
    void describe(Fields &f) override;

protected:
    virtual void press_row(int i, float x, const ControlEvent &e);
    bool skip_activate_ = false;    // the press did something of its own: a second click is no double one

private:
    friend class ListRows;
    bool rows_event(const ControlEvent &e);

    ControlId rows_;
    Vector<int> selection_;    // in order
    int current_ = -1;
    int drop_at_ = -1;
    int mark_ = -1;            // where a selection by Shift begins
    int dragged_ = -1;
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

    /* The ones that show, a row each. */
    const Vector<TreeNodeRef> &shown_nodes() const noexcept { return shown_; }
    int depth(int i) const noexcept { return depths_[static_cast<std::size_t>(i)]; }
    int count() const override { return static_cast<int>(shown_.size()); }
    /* The nodes changed, or were opened or closed. The chosen node stays chosen. */
    void refresh() override;
    TreeNodeRef selected_node() const;
    void set_selected_node(const TreeNodeRef &node);
    void set_open(const TreeNodeRef &node, bool on);
    void activate(int i) override;

    void draw_row(Painter &p, int i, Rect r, StateMask states) override;
    bool on_event(const ControlEvent &e) override;
    void describe(Fields &f) override;

protected:
    void press_row(int i, float x, const ControlEvent &e) override;

private:
    void collect(const Vector<TreeNodeRef> &nodes, int depth);
    float indent() const { return number("indent", 16.0f); }

    Vector<TreeNodeRef> shown_;
    Vector<int> depths_;
};

}  // namespace finlet

#endif
