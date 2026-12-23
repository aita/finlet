/* The control tree: ids, parents, order, destruction, and what setters accept. */
#include <cmath>
#include <limits>

#include "controls.hpp"

using namespace controls;

TEST(tree_ids_outlive_controls) {
    Tree tree;
    CHECK(tree.get({}) == nullptr);
    CHECK(tree.get({99, 1}) == nullptr);
    Control &a = tree.create();
    const ControlId id = a.id();
    CHECK(!id.none());
    CHECK(tree.get(id) == &a);
    CHECK(tree.destroy(a));
    CHECK(tree.get(id) == nullptr);
    Control &b = tree.create();   // in the same slot, but another control
    CHECK_EQ(b.id().index, id.index);
    CHECK(!(b.id() == id));
    CHECK(tree.get(id) == nullptr);
    CHECK_EQ(tree.size(), 1);
}

TEST(tree_children_in_order) {
    Tree tree;
    Control &p = tree.create(), &a = tree.create(), &b = tree.create(), &c = tree.create();
    CHECK(tree.add_child(p, a));
    CHECK(tree.add_child(p, b));
    CHECK(tree.add_child(p, c, 0));
    CHECK(p.children()[0] == &c && p.children()[1] == &a && p.children()[2] == &b);
    CHECK(tree.add_child(p, c, 1));   // counted without itself: between a and b
    CHECK(p.children()[0] == &a && p.children()[1] == &c && p.children()[2] == &b);
    CHECK(tree.add_child(p, a, 50));
    CHECK(p.children()[2] == &a);
    CHECK_EQ(p.children().size(), 3);
    CHECK(tree.detach(c));
    CHECK(c.parent() == nullptr && p.children().size() == 2);
    CHECK(tree.add_child(a, b));   // straight from one parent to another
    CHECK(b.parent() == &a && p.children().size() == 1);
    CHECK(&b.root() == &p && b.inside(p) && b.inside(b) && !p.inside(b));
}

TEST(tree_refuses_cycles_and_strangers) {
    Tree tree, other;
    Control &a = tree.create(), &b = tree.create(), &x = other.create();
    CHECK(tree.add_child(a, b));
    CHECK(!tree.add_child(a, a));
    CHECK(!tree.add_child(b, a));
    CHECK(!tree.add_child(a, x));
    CHECK(!other.add_child(x, a));
    CHECK(!tree.destroy(x));
    CHECK(a.parent() == nullptr && b.parent() == &a && x.parent() == nullptr);
}

TEST(tree_destroys_a_subtree_parents_first) {
    struct Log : ControlDelegate {
        Vector<std::uint64_t> order;
        bool intact = true;
        Control *outside = nullptr;
        void destroyed(Control &c) override {
            order.push_back(c.user());
            // Still whole, but nothing can take part of it away.
            if (c.user() == 1) {
                intact = intact && c.children().size() == 2 && !c.parent();
                intact = intact && !c.tree().detach(*c.children()[0]) && !c.tree().destroy(*c.children()[0]);
                intact = intact && !c.tree().add_child(*outside, *c.children()[1]) && !c.tree().add_child(c, *outside);
            }
        }
    } log;
    Tree tree;
    Control *made[5];
    for (std::uint64_t i = 0; i < 5; ++i) {
        made[i] = &tree.create(LayoutKind::place, &log);
        made[i]->set_user(i);
    }
    tree.add_child(*made[0], *made[1]);
    tree.add_child(*made[1], *made[2]);
    tree.add_child(*made[1], *made[3]);
    log.outside = made[4];
    CHECK(tree.destroy(*made[1]));
    CHECK(log.intact);
    CHECK(log.order.size() == 3 && log.order[0] == 1 && log.order[1] == 2 && log.order[2] == 3);
    CHECK(tree.size() == 2 && made[0]->children().empty());
}

TEST(tree_destroys_what_is_left) {
    Content content;
    {
        Tree tree;
        Control &a = tree.create(LayoutKind::place, &content);
        tree.add_child(a, tree.create(LayoutKind::place, &content));
        tree.create(LayoutKind::place, &content);
    }
    CHECK_EQ(content.destroyed_count, 3);
}

TEST(setters_refuse_bad_values) {
    Tree tree;
    Control &c = tree.create();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(c.set_min_size(vec2(3, 4)));
    CHECK(!c.set_min_size(vec2(-1, 4)));
    CHECK(!c.set_min_size(vec2(nan, 4)));
    CHECK(!c.set_min_size(vec2(unlimited, 4)));
    CHECK(is(c.min_size_asked(), 3, 4));   // nothing was stored
    CHECK(c.set_max_size(vec2(unlimited, 5)));
    CHECK(!c.set_max_size(vec2(5, -1)));
    CHECK(!c.set_max_size(vec2(nan, 5)));
    CHECK(std::isinf(float(c.max_size().x)) && float(c.max_size().y) == 5);
    CHECK(!c.set_size(vec2(1, -1)));
    CHECK(!c.set_position(vec2(nan, 0)));
    CHECK(!c.move_to(vec2(0, unlimited)));
    CHECK(c.set_position(vec2(-5, 0)));
    CHECK(!c.set_anchor(Anchor{1, 0, 0, 1}));
    CHECK(!c.set_anchor(Anchor{0, 0, 1.5f, 1}));
    CHECK(!c.set_anchor(Anchor{0, 0, nan, 1}));
    CHECK(!c.anchor());
    CHECK(c.set_offset(edges(-1, 2, 3, 4)));   // (an anchored control may reach outside)
    CHECK(!c.set_offset(edges(1, 2, 3, nan)));
    CHECK(!c.set_padding(edges(-1, 0, 0, 0)));
    CHECK(!c.set_margin(edges(0, 0, 0, -1)));
    CHECK(!c.set_grow(-1) && !c.set_shrink(nan) && !c.set_basis(-1.0f) && !c.set_gap(-2) && !c.set_gutter(-1));
    CHECK(!c.set_grow(2 * max_length));
    CHECK(c.set_basis(std::nullopt) && !c.basis());
    CHECK(!c.set_columns(0) && c.columns() == 2);
    CHECK(!c.set_design_size(vec2(320, 0)) && !c.design_size());
    CHECK(c.set_design_size(vec2(320, 200)) && c.design_size().has_value());
    CHECK(c.set_design_size(std::nullopt) && !c.design_size());
}
