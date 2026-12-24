/* Random changes and input to a tree and its router, from handlers and draws too. What it checks
   is little: the sanitizers (FINLET_SANITIZE) are what looks. A failure names its seed. */
#include <random>

#include "controls.hpp"
#include "finlet/scroll.hpp"
#include "finlet/ui.hpp"

using namespace controls;

namespace {

struct Chaos : ScrollDelegate {
    Ui ui;
    std::mt19937 rng;
    Vector<ControlId> known;
    int depth = 0;

    explicit Chaos(std::uint32_t seed) : rng(seed) {
        for (WindowId w = 0; w < 2; ++w) ui.set_window(w, vec2(300, 200), 1.0f);
    }

    int roll(int n) { return static_cast<int>(rng() % static_cast<std::uint32_t>(n)); }
    float at(int n) { return static_cast<float>(roll(n)); }
    Control *any() { return known.empty() ? nullptr : ui.tree().get(known[static_cast<std::size_t>(roll(static_cast<int>(known.size())))]); }

    void change() {
        Control *c = any(), *d = any();
        Tree &t = ui.tree();
        switch (roll(18)) {
        case 0: case 1: case 2: {
            if (t.size() > 60) break;
            Control &made = t.create(static_cast<LayoutKind>(roll(7)), roll(8) ? this : nullptr);
            made.set_size(vec2(at(150), at(100)));
            made.set_position(vec2(at(200), at(150)));
            made.set_focusable(roll(3) == 0);
            known.push_back(made.id());
            if (c && roll(4)) t.add_child(*c, made);
            else ui.router().add_root(made, static_cast<WindowId>(roll(2)));
            break;
        }
        case 3: if (c && roll(2)) t.destroy(*c); break;
        case 4: if (c) t.detach(*c); break;
        case 5: case 6: if (c && d) t.add_child(*c, *d, static_cast<std::size_t>(roll(4))); break;
        case 7: if (c) ui.router().add_root(*c, static_cast<WindowId>(roll(2))); break;
        case 8: if (c) ui.router().remove_root(*c); break;
        case 9: if (c) c->set_visible(roll(3) != 0); break;
        case 10: if (c) c->set_disabled(roll(3) == 0); break;
        case 11: if (c) c->set_modal(roll(4) == 0); break;
        case 12: if (c) ui.router().capture(*c, static_cast<std::uint64_t>(roll(2))); break;
        case 13: if (c) ui.router().focus(*c); break;
        case 14: if (c) ui.router().start_drag(*c, 5, static_cast<std::uint64_t>(roll(2))); break;
        case 15: if (c) c->set_z(roll(5) - 2); break;
        case 16: if (c) c->scroll_to(vec2(at(50), at(50))); break;
        default:
            if (roll(4) == 0) ui.forget_window(1);
            else ui.set_window(1, vec2(100.0f + at(200), 150), 1.0f);
        }
    }
    void nested(int one_in) {
        if (depth > 2 || roll(one_in)) return;
        ++depth;
        change();
        --depth;
    }

    Vec2 content_size(Control &, std::optional<float>) override { return nested(40), vec2(20, 10); }
    void arrange(Control &c, Rect r) override {
        nested(10);
        for (std::size_t i = 0; i < c.children().size(); ++i) ui.tree().place(*c.children()[i], r);
    }
    bool event(Control &c, const ControlEvent &e) override {
        const ControlId id = c.id();
        nested(6);
        if (!ui.tree().get(id)) return true;
        if (c.kind() == LayoutKind::scroll) return ScrollDelegate::event(c, e);
        return roll(3) == 0;
    }
    void draw(Control &c, Painter &p) override {
        nested(10);
        ControlDelegate::draw(c, p);
    }

    void input() {
        constexpr EventType kinds[] = {EventType::pointer_move, EventType::pointer_move, EventType::pointer_down,
                                       EventType::pointer_up,   EventType::pointer_leave, EventType::pointer_cancel,
                                       EventType::wheel,        EventType::key_down,     EventType::window_blur};
        Event e;
        e.type = kinds[roll(9)];
        e.window = static_cast<WindowId>(roll(8) == 0);
        e.pointer = static_cast<std::uint64_t>(roll(2));
        e.kind = e.pointer ? PointerKind::touch : PointerKind::mouse;
        e.pos = {at(300), at(200)};
        e.delta = {0.0f, at(5) - 2.0f};
        if (e.type == EventType::pointer_down || e.type == EventType::pointer_up) e.button = PointerButton::left;
        if (e.type == EventType::key_down) e.key = Key::tab;
        ui.handle(e);
    }
    /* What must hold between two steps. */
    bool sound() {
        for (ControlId id : known) {
            const Control *c = ui.tree().get(id);
            if (!c) continue;
            for (const Control *k : c->children())
                if (k->parent() != c) return false;
            if (c->parent() && c->parent()->inside(*c)) return false;
        }
        return true;
    }
};

}  // namespace

TEST(random_changes_and_input) {
    for (std::uint32_t seed = 1; seed <= 150; ++seed) {
        Chaos c(seed);
        bool sound = true;
        for (int step = 0; step < 150 && sound; ++step) {
            for (int i = c.roll(3); i-- > 0;) c.change();
            c.input();
            if (c.roll(3) == 0) c.ui.frame(step * 0.1);
            sound = c.sound();
        }
        if (!sound) std::printf("  seed %u\n", seed);
        CHECK(sound);
        // (The tree goes before what its controls call.)
        for (ControlId id : c.known)
            if (Control *k = c.ui.tree().get(id)) c.ui.tree().destroy(*k);
    }
}
