/* A log of events, and a pointer to make them with, for the gesture and scroll tests. */
#ifndef FINLET_TESTS_POINTING_HPP
#define FINLET_TESTS_POINTING_HPP

#include <functional>
#include <string>

#include "controls.hpp"
#include "finlet/router.hpp"

namespace pointing {

using namespace controls;

inline const char *kind_name(ControlEventKind k) {
    static constexpr const char *names[] = {"enter", "exit",  "down", "up",   "click", "drag",  "cancel", "wheel",
                                            "start", "long", "enter+", "over", "leave+", "drop", "end",
                                            "focus", "blur",  "key",  "key_up", "confirm", "dismiss", "text", "compose",
                                            "files", "files-", "files!"};
    return names[static_cast<int>(k)];
}

/* Logs "name:kind/phase" for each event but enter and exit. */
struct Log {
    std::string text;
    ControlEvent last;
    std::function<bool(Control &, const ControlEvent &)> on;

    static char name(const Control &c) { return static_cast<char>(c.user()); }
    bool event(Control &c, const ControlEvent &e) {
        if (e.kind != ControlEventKind::enter && e.kind != ControlEventKind::exit) {
            if (!text.empty()) text += ' ';
            text += name(c);
            text += ':';
            text += kind_name(e.kind);
            text += e.phase == Phase::capture ? "/c" : e.phase == Phase::bubble ? "/b" : "";
            last = e;
        }
        return on && on(c, e);
    }
    std::string take() { return std::exchange(text, {}); }
};

struct LogDelegate : ControlDelegate {
    Log &log;
    explicit LogDelegate(Log &l) : log(l) {}
    bool event(Control &c, const ControlEvent &e) override { return log.event(c, e); }
};

struct Pointing {
    Log log;
    LogDelegate logs{log};
    Tree tree;
    Router router{tree};
    double now = 0.0;

    Pointing() { router.set_window_size(0, vec2(400, 300)); }

    Control &make(char name, Control *parent, float x, float y, float w, float h,
                  LayoutKind kind = LayoutKind::place, ControlDelegate *delegate = nullptr) {
        Control &c = tree.create(kind, delegate ? delegate : &logs);
        c.set_user(static_cast<std::uint64_t>(name));
        c.set_position(vec2(x, y));
        c.set_size(vec2(w, h));
        if (parent) CHECK(tree.add_child(*parent, c));
        else CHECK(router.add_root(c));
        return c;
    }
    Event event(EventType type, float x, float y, std::uint64_t pointer) const {
        Event e;
        e.type = type;
        e.time = now;
        e.pos = {x, y};
        e.pointer = pointer;
        e.kind = pointer ? PointerKind::touch : PointerKind::mouse;
        return e;
    }
    bool move(float x, float y, std::uint64_t pointer = 0) {
        return router.handle(event(EventType::pointer_move, x, y, pointer));
    }
    bool down(float x, float y, std::uint64_t pointer = 0, PointerButton b = PointerButton::left) {
        Event e = event(EventType::pointer_down, x, y, pointer);
        e.button = b;
        return router.handle(e);
    }
    bool up(float x, float y, std::uint64_t pointer = 0, PointerButton b = PointerButton::left) {
        Event e = event(EventType::pointer_up, x, y, pointer);
        e.button = b;
        return router.handle(e);
    }
    bool wheel(float x, float y, float dx, float dy, std::uint16_t mods = mod_none) {
        Event e = event(EventType::wheel, x, y, 0);
        e.delta = {dx, dy};
        e.mods = mods;
        return router.handle(e);
    }
    std::string took() { return log.take(); }
};

inline bool same(const std::string &got, const char *want) {
    if (got == want) return true;
    std::printf("  got \"%s\"\n  expected \"%s\"\n", got.c_str(), want);
    return false;
}

}  // namespace pointing

#endif
