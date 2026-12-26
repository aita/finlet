#include <algorithm>
#include <cmath>

#include "finlet/control.hpp"

namespace finlet {

using V = basic::Vec2;   // the layout works in Finlet's own types

namespace {

struct Box {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

/* `lo` wins over `hi`. */
template <class T>
T limited(T v, T lo, T hi) noexcept { return std::max(lo, std::min(v, hi)); }

float positive(float v) noexcept { return std::max(0.0f, v); }

/* What a delegate measured, as a length the layout can count with. */
float measured(float v) noexcept { return v > 0.0f ? std::min(v, max_length) : 0.0f; }

Align own_or(AlignSelf own, Align container) noexcept {
    switch (own) {
    case AlignSelf::stretch: return Align::stretch;
    case AlignSelf::start: return Align::start;
    case AlignSelf::center: return Align::center;
    case AlignSelf::end: return Align::end;
    default: return container;
    }
}

float aligned(Align how, float room, float size) noexcept {
    if (how == Align::center) return (room - size) / 2.0f;
    if (how == Align::end) return room - size;
    return 0.0f;
}

/* Gives the free room to the entries by their weights. */
void share(Vector<float> &sizes, const Vector<float> &weights, float free) {
    float total = 0.0f;
    for (float w : weights) total += w;
    if (!(free > 0.0f) || !(total > 0.0f)) return;
    for (std::size_t i = 0; i < sizes.size(); ++i) sizes[i] += free * (weights[i] / total);
}

float sum(const Vector<float> &v) noexcept {
    float s = 0.0f;
    for (float x : v) s += x;
    return s;
}

/* The room `n` gaps between `n + 1` things take. */
float gaps(float gap, std::size_t things) noexcept { return things > 1 ? gap * static_cast<float>(things - 1) : 0.0f; }

/* A child of a flex while its line is worked out. Along the line in double: the
   shares of one line must add up to its room. */
struct Item {
    Control *k = nullptr;
    float before = 0.0f, after = 0.0f;               // its margins along the line
    float cross_before = 0.0f, cross_after = 0.0f;   // and across it
    double lo = 0.0, hi = 0.0;                       // the sizes it may take along the line
    double base = 0.0;                               // its basis
    double start = 0.0;                              // its basis, held to lo..hi
    double size = 0.0;                               // what it gets
    double grow = 0.0, shrink = 0.0;
    float cross = 0.0f;                              // its own size across
    Align align = Align::stretch;
    bool settled = false;
    Box place;                                       // the result: x, w along the line; y, h across

    double outer(double v) const noexcept { return v + before + after; }
};

/* Shares a line's free (or missing) room among its items, as CSS flexbox resolves
   flexible lengths: by grow when there is room to spare, else by shrink times the
   basis. An item that reaches its minimum or maximum is settled there, and the
   others share the rest again. */
void resolve(std::span<Item> line, double room, double gap) {
    double fixed = gap * static_cast<double>(line.size() - 1);
    double wanted = 0.0;
    for (const Item &it : line) {
        fixed += static_cast<double>(it.before) + it.after;
        wanted += it.start;
    }
    const bool growing = fixed + wanted < room;
    std::size_t open = 0;
    for (Item &it : line) {
        const double weight = growing ? it.grow : it.shrink;
        it.settled = weight <= 0.0 || (growing ? it.base > it.start : it.base < it.start);
        it.size = it.settled ? it.start : it.base;
        open += !it.settled;
    }
    double first_free = 0.0;
    for (bool first = true; open > 0; first = false) {
        double free = room - fixed;
        double weights = 0.0, scaled = 0.0;
        for (const Item &it : line) {
            free -= it.size;
            if (it.settled) continue;
            weights += growing ? it.grow : it.shrink;
            scaled += it.shrink * it.base;
        }
        if (first) first_free = free;
        // Weights that add up to less than 1 share only that part of the room.
        if (weights < 1.0 && std::fabs(first_free * weights) < std::fabs(free)) free = first_free * weights;
        double off = 0.0;   // how far the limits moved the items in all
        for (Item &it : line) {
            if (it.settled) continue;
            if (growing) it.size = it.base + free * (it.grow / weights);
            else it.size = scaled > 0.0 ? it.base + free * (it.shrink * it.base / scaled) : it.base;
            off += limited(it.size, it.lo, it.hi) - it.size;
        }
        const bool all = std::fabs(off) < 1.0e-6;
        const std::size_t before = open;
        for (Item &it : line) {
            if (it.settled) continue;
            const double held = limited(it.size, it.lo, it.hi);
            if (all || (off > 0.0 ? held > it.size : held < it.size)) {
                it.settled = true;
                it.size = held;
                --open;
            } else {
                it.size = it.base;
            }
        }
        if (open == before) break;   // (cannot happen: some item was moved by its limit)
    }
}

/* Where a line's first item starts, and the room added between items. A line
   whose items do not fit starts at the start in every mode, so that nothing is
   pushed past the edge a scroll could not reach. */
std::pair<double, double> justified(Justify how, double free, std::size_t items) noexcept {
    const auto n = static_cast<double>(items);
    if (!(free > 0.0)) return {0.0, 0.0};
    switch (how) {
    case Justify::center: return {free / 2.0, 0.0};
    case Justify::end: return {free, 0.0};
    case Justify::space_between: return {0.0, items > 1 ? free / (n - 1.0) : 0.0};
    case Justify::space_around: return {free / n / 2.0, free / n};
    case Justify::space_evenly: return {free / (n + 1.0), free / (n + 1.0)};
    default: return {0.0, 0.0};
    }
}

}  // namespace

/* One pass over a tree: every function here runs inside one (see Scope). */
struct LayoutPass {
    /* Starts a pass unless one runs: what is measured is kept until it ends, since
       every container above a control asks for its minimum size again. */
    struct Scope {
        Tree &tree;
        bool outermost;
        explicit Scope(Tree &t) noexcept : tree(t), outermost(!t.measuring_) {
            if (!outermost) return;
            t.measuring_ = true;
            ++t.pass_;
        }
        ~Scope() {
            if (outermost) tree.measuring_ = false;
        }
        Scope(const Scope &) = delete;
        Scope &operator=(const Scope &) = delete;
    };

    template <class F>
    static void each(const Control &c, F &&f) {
        for (Control *k : c.children_)
            if (k->visible_) f(*k);
    }

    // ---- measure ----

    /* A delegate's answer; it may change nothing meanwhile, not even inside a
       control that is being arranged. */
    static V ask_size(Control &c, std::optional<float> width) {
        if (!c.delegate_) return {};
        Control *arranging = std::exchange(c.tree_.arranging_, nullptr);
        auto s = as<V>(c.delegate_->content_size(c, width));
        c.tree_.arranging_ = arranging;
        return {measured(s.x), measured(s.y)};
    }

    static bool depends(Control &c) {
        if (c.depends_pass_ == c.tree_.pass_) return c.kept_depends_;
        bool v = false;
        auto any_child = [&v](Control &k) { v = v || depends(k); };
        switch (c.kind_) {
        case LayoutKind::place:
        case LayoutKind::custom:
            if (c.delegate_) {
                Control *arranging = std::exchange(c.tree_.arranging_, nullptr);
                v = c.delegate_->height_depends_on_width(c);
                c.tree_.arranging_ = arranging;
            }
            break;
        case LayoutKind::panel:
            each(c, [&v](Control &k) { v = v || (k.anchor_ && depends(k)); });
            break;
        case LayoutKind::flex:
            v = c.wrap_ && c.direction_ == Direction::row;
            each(c, any_child);
            break;
        case LayoutKind::grid: each(c, any_child); break;
        case LayoutKind::center: break;
        case LayoutKind::scroll:
            // Scrolling only sideways, its height is its contents' at its width.
            if (!c.scrolls_y_) each(c, any_child);
            break;
        }
        c.depends_pass_ = c.tree_.pass_;
        c.kept_depends_ = v;
        return v;
    }

    static V min_size(Control &c) {
        if (c.min_pass_ == c.tree_.pass_) return c.kept_min_;
        V s = content_size(c, std::nullopt);
        const basic::Edges &in = c.box().padding;
        s = {std::max(s.x + in.left + in.right, c.min_.x), std::max(s.y + in.top + in.bottom, c.min_.y)};
        c.min_pass_ = c.tree_.pass_;
        c.kept_min_ = s;
        return s;
    }

    static float height_for(Control &c, float width) {
        if (!depends(c)) return min_size(c).y;
        if (c.heights_pass_ != c.tree_.pass_) {
            c.heights_pass_ = c.tree_.pass_;
            c.kept_heights_.clear();
        }
        for (const auto &[w, h] : c.kept_heights_)
            if (w == width) return h;
        const basic::Edges &in = c.box().padding;
        const float inner = positive(width - in.left - in.right);
        const float h = std::max(content_size(c, inner).y + in.top + in.bottom, c.min_.y);
        c.kept_heights_.push_back({width, h});
        return h;
    }

    /* The room a control takes in a container: its minimum size and its margin. */
    static V outer(Control &k) {
        const V m = min_size(k);
        const basic::Edges &out = k.box().margin;
        return {m.x + out.left + out.right, m.y + out.top + out.bottom};
    }

    static V content_size(Control &c, std::optional<float> width) {
        switch (c.kind_) {
        case LayoutKind::panel: return panel_size(c, width);
        case LayoutKind::flex: return flex_size(c, width);
        case LayoutKind::grid: return grid_size(c, width);
        case LayoutKind::center: {
            V s;
            each(c, [&s](Control &k) {
                const V o = outer(k);
                s = {std::max(s.x, o.x), std::max(s.y, o.y)};
            });
            return s;
        }
        case LayoutKind::scroll: return scroll_size(c, width);
        default: return ask_size(c, width);
        }
    }

    static V panel_size(Control &c, std::optional<float> width) {
        V s;
        each(c, [&](Control &k) {
            if (!k.anchor_) return;
            const basic::Edges &o = k.offset_;
            float w = min_size(k).x;
            s.x = std::max(s.x, w + o.left + o.right);
            if (width && k.anchor_->right > k.anchor_->left) {
                const float stretched = *width * (k.anchor_->right - k.anchor_->left) - o.left - o.right;
                w = limited(stretched, w, k.max_.x);
            } else {
                w = std::max(w, k.size_.x);
            }
            s.y = std::max(s.y, height_for(k, w) + o.top + o.bottom);
        });
        return s;
    }

    // ---- a child in a cell ----

    /* A child in a cell of w x h, less its margin: its box within the cell. The
       width is settled first, and the height is the one it needs at that width. */
    static Box in_cell(Control &k, float w, float h, Align across, Align down) {
        const basic::Edges &m = k.box().margin;
        const float room_w = positive(w - m.left - m.right);
        const float room_h = positive(h - m.top - m.bottom);
        Box b;
        const float lo_w = min_size(k).x;
        b.w = across == Align::stretch ? limited(room_w, lo_w, k.max_.x) : lo_w;
        const float lo_h = height_for(k, b.w);
        b.h = down == Align::stretch ? limited(room_h, lo_h, k.max_.y) : lo_h;
        b.x = m.left + aligned(across, room_w, b.w);
        b.y = m.top + aligned(down, room_h, b.h);
        return b;
    }

    static void set(Control &c, float x, float y, float w, float h) noexcept { c.rect_ = {x, y, w, h}; }

    /* With the edges on whole pixels; the size is the difference of the edges. */
    static void set_rounded(Control &c, float x, float y, float w, float h) noexcept {
        const float l = std::floor(x + 0.5f), t = std::floor(y + 0.5f);
        set(c, l, t, std::floor(x + w + 0.5f) - l, std::floor(y + h + 0.5f) - t);
    }

    // ---- flex ----

    static V flex_size(Control &c, std::optional<float> width) {
        const bool column = c.direction_ == Direction::column;
        V most, total;
        std::size_t n = 0;
        each(c, [&](Control &k) {
            const V o = outer(k);
            most = {std::max(most.x, o.x), std::max(most.y, o.y)};
            total = add(total, o);
            ++n;
        });
        if (n == 0) return {};
        const float between = gaps(c.box().gap, n);
        Vector<Item> items;
        if (column) {
            if (c.wrap_) return most;   // (it wraps at the height it is given)
            if (!width) return {most.x, total.y + between};
            return {most.x, flex_solve(c, std::nullopt, *width, items).x};
        }
        const float w = c.wrap_ ? most.x : total.x + between;
        if (!width) return {w, most.y};
        return {w, flex_solve(c, *width, std::nullopt, items).y};
    }

    static void flex_arrange(Control &c) {
        const basic::Rect in = c.content_box();
        const bool column = c.direction_ == Direction::column;
        Vector<Item> items;
        if (column) flex_solve(c, in.h, in.w, items);
        else flex_solve(c, in.w, in.h, items);
        for (const Item &it : items) {
            const Box &p = it.place;
            if (column) set_rounded(*it.k, in.x + p.y, in.y + p.x, p.h, p.w);
            else set_rounded(*it.k, in.x + p.x, in.y + p.y, p.w, p.h);
        }
    }

    /* Lays the children out with `room` along the main axis and `across` the other
       (none: as much as they need). Returns the extents: x along, y across. */
    static V flex_solve(Control &c, std::optional<float> room, std::optional<float> across, Vector<Item> &items) {
        const bool column = c.direction_ == Direction::column;
        const double gap = c.box().gap;
        each(c, [&](Control &k) {
            const basic::Edges &m = k.box().margin;
            const float min_w = min_size(k).x;
            Item it;
            it.k = &k;
            it.align = own_or(k.align_self_, c.align_);
            if (column) {
                // The width first: the height follows it. (In wrapped lines only a child
                // whose height follows its width is measured at the whole width; the
                // others keep the lines as thin as they are.)
                it.cross = min_w;
                if (it.align == Align::stretch && across && (!c.wrap_ || depends(k)))
                    it.cross = limited(*across - m.left - m.right, min_w, k.max_.x);
                it.lo = height_for(k, it.cross);
                it.hi = k.max_.y;
                it.before = m.top, it.after = m.bottom, it.cross_before = m.left, it.cross_after = m.right;
            } else {
                it.lo = min_w;
                it.hi = k.max_.x;
                it.before = m.left, it.after = m.right, it.cross_before = m.top, it.cross_after = m.bottom;
            }
            it.hi = std::max(it.hi, it.lo);
            it.base = k.basis_ ? static_cast<double>(*k.basis_) : it.lo;
            it.size = it.start = limited(it.base, it.lo, it.hi);
            it.grow = k.grow_;
            it.shrink = k.shrink_;
            items.push_back(it);
        });
        if (items.empty()) return {};

        struct Line {
            std::size_t first, count;
            double used;
            float thick;
        };
        Vector<Line> lines;
        lines.push_back({0, 0, 0.0, 0.0f});
        for (std::size_t i = 0; i < items.size(); ++i) {
            const double need = items[i].outer(items[i].start);
            Line *line = &lines.back();
            // (A little slack: widths that were shares of this room add up to it only nearly.)
            if (c.wrap_ && room && line->count > 0 && line->used + gap + need > static_cast<double>(*room) + 1.0e-3) {
                lines.push_back({i, 0, 0.0, 0.0f});
                line = &lines.back();
            }
            line->used += (line->count > 0 ? gap : 0.0) + need;
            ++line->count;
        }

        float thickness = 0.0f;
        for (Line &line : lines) {
            const std::span<Item> in = std::span(items).subspan(line.first, line.count);
            if (room) resolve(in, *room, gap);
            line.used = gap * static_cast<double>(line.count - 1);
            for (Item &it : in) {
                if (!column) it.cross = height_for(*it.k, static_cast<float>(it.size));
                line.used += it.outer(it.size);
                line.thick = std::max(line.thick, it.cross + it.cross_before + it.cross_after);
            }
            thickness += line.thick;
        }
        if (across) {
            if (!c.wrap_) {
                lines[0].thick = *across;
            } else if (const float spare = *across - thickness - gaps(c.box().gap, lines.size()); spare > 0.0f) {
                for (Line &line : lines) line.thick += spare / static_cast<float>(lines.size());
            }
        }

        double extent = 0.0;
        float at = 0.0f;
        for (const Line &line : lines) {
            const auto [start, between] =
                justified(c.justify_, room ? static_cast<double>(*room) - line.used : 0.0, line.count);
            double pos = start;
            for (Item &it : std::span(items).subspan(line.first, line.count)) {
                Control &k = *it.k;
                const float avail = positive(line.thick - it.cross_before - it.cross_after);
                float cross = it.cross;
                if (it.align == Align::stretch)
                    cross = column ? limited(avail, min_size(k).x, k.max_.x) : limited(avail, it.cross, k.max_.y);
                it.place = {static_cast<float>(pos + it.before),
                            at + it.cross_before + aligned(it.align, avail, cross), static_cast<float>(it.size), cross};
                pos += it.outer(it.size) + gap + between;
            }
            extent = std::max(extent, start + line.used + between * static_cast<double>(line.count - 1));
            at += line.thick + c.box().gap;
        }
        return {static_cast<float>(extent), at - c.box().gap};
    }

    // ---- grid ----

    struct Cells {
        Vector<Control *> kids;
        Vector<float> widths, heights;   // of the columns, of the rows
        Vector<float> row_weights;
    };

    /* The cells, the columns sharing `room` when it is given, and the rows as high as
       the children need at those widths. */
    static Cells grid_cells(Control &c, std::optional<float> room) {
        Cells g;
        each(c, [&g](Control &k) { g.kids.push_back(&k); });
        const std::size_t n = g.kids.size(), columns = c.columns_;
        if (n == 0) return g;
        g.widths.resize(std::min(n, columns));
        g.heights.resize((n - 1) / columns + 1);
        g.row_weights.resize(g.heights.size());
        Vector<float> column_weights(g.widths.size());
        for (std::size_t i = 0; i < n; ++i) {
            Control &k = *g.kids[i];
            const std::size_t col = i % columns, row = i / columns;
            g.widths[col] = std::max(g.widths[col], outer(k).x);
            column_weights[col] = std::max(column_weights[col], k.grow_);
            g.row_weights[row] = std::max(g.row_weights[row], k.grow_);
        }
        if (room) share(g.widths, column_weights, *room - sum(g.widths) - gaps(c.box().gap, g.widths.size()));
        for (std::size_t i = 0; i < n; ++i) {
            Control &k = *g.kids[i];
            float &h = g.heights[i / columns];
            if (depends(k)) {
                const Align across = own_or(k.justify_self_, Align::stretch);
                const Box b = in_cell(k, g.widths[i % columns], 0.0f, across, Align::start);
                h = std::max(h, b.h + k.box().margin.top + k.box().margin.bottom);
            } else {
                h = std::max(h, outer(k).y);
            }
        }
        return g;
    }

    static V grid_size(Control &c, std::optional<float> width) {
        Cells g = grid_cells(c, std::nullopt);
        if (g.kids.empty()) return {};
        const float w = sum(g.widths) + gaps(c.box().gap, g.widths.size());
        if (width && depends(c)) g = grid_cells(c, width);
        return {w, sum(g.heights) + gaps(c.box().gap, g.heights.size())};
    }

    static void grid_arrange(Control &c) {
        const basic::Rect in = c.content_box();
        Cells g = grid_cells(c, in.w);
        if (g.kids.empty()) return;
        share(g.heights, g.row_weights, in.h - sum(g.heights) - gaps(c.box().gap, g.heights.size()));
        const std::size_t columns = c.columns_;
        float y = in.y;
        for (std::size_t row = 0; row < g.heights.size(); ++row) {
            float x = in.x;
            for (std::size_t col = 0; col < g.widths.size() && row * columns + col < g.kids.size(); ++col) {
                Control &k = *g.kids[row * columns + col];
                const Box b = in_cell(k, g.widths[col], g.heights[row], own_or(k.justify_self_, Align::stretch),
                                      own_or(k.align_self_, Align::stretch));
                set_rounded(k, x + b.x, y + b.y, b.w, b.h);
                x += g.widths[col] + c.box().gap;
            }
            y += g.heights[row] + c.box().gap;
        }
    }

    // ---- scroll ----

    /* The width a scroll's child takes, margin and all: the view's, up to its
       maximum, and at least what it needs where the scroll moves sideways. */
    static float scroll_width(const Control &c, Control &k, float view_w) {
        const float w = std::min(view_w, k.max_.x + k.box().margin.left + k.box().margin.right);
        return c.scrolls_x_ ? std::max(outer(k).x, w) : w;
    }
    /* And the height it needs at that width (margin and all, both). */
    static float scroll_height(Control &k, float width) {
        const basic::Edges &m = k.box().margin;
        return height_for(k, positive(width - m.left - m.right)) + m.top + m.bottom;
    }

    static V scroll_size(Control &c, std::optional<float> width) {
        V s;
        each(c, [&](Control &k) {
            V o = outer(k);
            if (width && !c.scrolls_y_) o.y = scroll_height(k, scroll_width(c, k, *width));
            s = {std::max(s.x, o.x), std::max(s.y, o.y)};
        });
        // Nothing along an axis that scrolls; across one, room for its position bar.
        return {c.scrolls_x_ ? 0.0f : s.x + (c.scrolls_y_ ? c.gutter() : 0.0f),
                c.scrolls_y_ ? 0.0f : s.y + (c.scrolls_x_ ? c.gutter() : 0.0f)};
    }

    static void scroll_arrange(Control &c) {
        const basic::Rect in = c.content_box();
        const float g = c.gutter();
        auto needed_height = [&c](float view_w) {
            float h = 0.0f;
            each(c, [&](Control &k) { h = std::max(h, scroll_height(k, scroll_width(c, k, view_w))); });
            return h;
        };
        float needed_width = 0.0f;
        each(c, [&needed_width](Control &k) { needed_width = std::max(needed_width, outer(k).x); });
        // A gutter beside the contents along each axis they overflow; the one at the
        // bottom may make them overflow downwards too.
        bool bar_y = c.scrolls_y_ && needed_height(in.w) > in.h;
        const bool bar_x = c.scrolls_x_ && needed_width > in.w - (bar_y ? g : 0.0f);
        if (bar_x && !bar_y) bar_y = c.scrolls_y_ && needed_height(in.w) > in.h - g;
        c.view_ = {positive(in.w - (bar_y ? g : 0.0f)), positive(in.h - (bar_x ? g : 0.0f))};
        c.contents_ = {};
        each(c, [&c](Control &k) {
            const basic::Edges &m = k.box().margin;
            const float w = scroll_width(c, k, c.view_.x);
            const float h = std::max(scroll_height(k, w), std::min(c.view_.y, k.max_.y + m.top + m.bottom));
            c.contents_ = {std::max(c.contents_.x, w), std::max(c.contents_.y, h)};
            set(k, 0.0f, 0.0f, w, h);   // (margin and all, until the offset is known)
        });
        const V most = c.scroll_limit();
        if (std::exchange(c.to_end_, false)) c.scroll_.y = most.y;
        c.scroll_ = {std::clamp(c.scroll_.x, 0.0f, most.x), std::clamp(c.scroll_.y, 0.0f, most.y)};
        each(c, [&](Control &k) {
            const basic::Edges &m = k.box().margin;
            set(k, in.x + m.left - c.scroll_.x, in.y + m.top - c.scroll_.y, positive(k.rect_.w - m.left - m.right),
                positive(k.rect_.h - m.top - m.bottom));
        });
    }

    // ---- anchors, and controls that stay where they were put ----

    /* One axis of an anchored control: stretched between two anchors, less its
       offsets and up to its maximum; or at one anchor point, as big as asked or as
       its minimum, the same fraction of it on the anchor, moved by its position. */
    static std::pair<float, float> anchored_axis(float a0, float a1, float inset0, float inset1, float moved,
                                                 float asked, float lo, float hi, float parent) noexcept {
        if (a1 > a0) {
            const float start = parent * a0 + inset0;
            return {start, limited(parent * a1 - inset1 - start, lo, hi)};
        }
        const float size = std::max(asked, lo);
        return {parent * a0 - size * a0 + moved, size};
    }

    static void anchored(Control &k, const basic::Rect &in) {
        const Anchor a = *k.anchor_;
        const basic::Edges &o = k.offset_;
        const auto [x, w] = anchored_axis(a.left, a.right, o.left, o.right, k.position_.x, k.size_.x, min_size(k).x,
                                          k.max_.x, in.w);
        const auto [y, h] = anchored_axis(a.top, a.bottom, o.top, o.bottom, k.position_.y, k.size_.y,
                                          height_for(k, w), k.max_.y, in.h);
        set(k, in.x + x, in.y + y, w, h);
    }

    static void put(Control &k) {
        const float w = std::max(k.size_.x, min_size(k).x);
        set(k, k.position_.x, k.position_.y, w, std::max(k.size_.y, height_for(k, w)));
    }

    // ---- the pass ----

    static void arrange(Control &c) {
        const basic::Rect in = c.content_box();
        switch (c.kind_) {
        case LayoutKind::place:
        case LayoutKind::panel:
            each(c, [&in](Control &k) {
                if (k.anchor_) anchored(k, in);
                else put(k);
            });
            break;
        case LayoutKind::flex: flex_arrange(c); break;
        case LayoutKind::grid: grid_arrange(c); break;
        case LayoutKind::center:
            each(c, [&in](Control &k) {
                const Box b = in_cell(k, in.w, in.h, Align::center, Align::center);
                set(k, in.x + b.x, in.y + b.y, b.w, b.h);
            });
            break;
        case LayoutKind::scroll: scroll_arrange(c); break;
        case LayoutKind::custom:
            if (c.delegate_) {
                c.tree_.arranging_ = &c;
                c.delegate_->arrange(c, as<finlet::Rect>(in));
                c.tree_.arranging_ = nullptr;
            }
            break;
        }
        each(c, [](Control &k) { arrange(k); });
    }

    /* Sizes a root with a design size for its canvas, and notes its scale. */
    static void design(Control &r, V canvas) noexcept {
        float k = std::min(canvas.x / r.design_.x, canvas.y / r.design_.y);
        if (!(k > 0.0f) || !std::isfinite(k)) k = 1.0f;
        if (r.scale_mode_ == ScaleMode::fit) {
            set(r, 0.0f, 0.0f, r.design_.x, r.design_.y);
            r.root_transform_ = {k, (canvas.x - r.design_.x * k) / 2.0f, (canvas.y - r.design_.y * k) / 2.0f};
        } else {
            set(r, 0.0f, 0.0f, canvas.x / k, canvas.y / k);
            r.root_transform_ = {k, 0.0f, 0.0f};
        }
    }

    static void run(Control &r, V canvas) {
        const Scope pass(r.tree_);
        // Before the pass: what changes during it, beyond what it still arranges, is
        // for the next one.
        r.dirty_ = false;
        r.styled_ = r.tree_.style_layout_;
        r.canvas_ = canvas;
        r.root_transform_ = {};
        if (r.design_.x > 0.0f) design(r, canvas);
        else if (r.anchor_) anchored(r, {0.0f, 0.0f, canvas.x, canvas.y});
        else put(r);
        arrange(r);
    }
};

Vec2 Control::min_size() {
    const LayoutPass::Scope pass(tree_);
    return as<Vec2>(LayoutPass::min_size(*this));
}

float Control::height_for(float width) {
    const LayoutPass::Scope pass(tree_);
    return LayoutPass::height_for(*this, measured(width));
}

namespace {
V usable(V canvas) noexcept { return {measured(canvas.x), measured(canvas.y)}; }
}  // namespace

bool Tree::needs_layout(const Control &root, Vec2 canvas) const noexcept {
    if (&root.tree_ != this || root.parent_ || root.dying_) return false;
    if (root.dirty_) return true;
    // (Opened for a control in another root, whose styles it takes.)
    if (!root.style_from_.none() && root.styled_ != style_layout_) return true;
    return (root.anchor_ || root.design_.x > 0.0f) && !equal(root.canvas_, usable(as<V>(canvas)));
}

bool Tree::layout(Control &root, Vec2 canvas) {
    if (measuring_ || painting_ || !needs_layout(root, canvas)) return false;
    LayoutPass::run(root, usable(as<V>(canvas)));
    return true;
}

bool Tree::place(Control &c, Rect r) {
    auto b = as<basic::Rect>(r);
    if (&c.tree_ != this || !std::isfinite(b.x) || !std::isfinite(b.y)) return false;
    LayoutPass::set(c, b.x, b.y, measured(b.w), measured(b.h));
    return true;
}

bool Tree::place_rounded(Control &c, Rect r) {
    auto b = as<basic::Rect>(r);
    if (&c.tree_ != this || !std::isfinite(b.x) || !std::isfinite(b.y)) return false;
    LayoutPass::set_rounded(c, b.x, b.y, measured(b.w), measured(b.h));
    return true;
}

}  // namespace finlet
