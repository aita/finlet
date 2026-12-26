/*
 * Keyboard shortcuts of a Router: looked up for a key that no control handled, from
 * the focused control outwards (the nearest scope wins), then among the global ones.
 */
#ifndef FINLET_SHORTCUT_HPP
#define FINLET_SHORTCUT_HPP

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "finlet/control.hpp"
#include "finlet/input.hpp"
#include "finlet/memory.hpp"
#include "finlet/types.hpp"

namespace finlet {

struct Shortcut {
    /* The key by what it types without modifiers on the user's layout: 'z' is the key
       labelled Z. Either case. On a layout whose key types no ASCII character (Russian),
       the key that types it on a US one. 0: `key` says which. */
    char32_t character = 0;
    /* The key by its place, for the ones that type nothing (Key::f5, Key::delete_). */
    Key key = Key::unknown;
    /* Exactly the Modifiers held; mod_primary stands for Ctrl, or Command on macOS. */
    std::uint16_t mods = mod_none;
    /* Works while the focus is on this control or inside it, and goes when it is
       destroyed. None: a global one. */
    ControlId scope;
    /* What the program keeps with it. */
    std::uint64_t user = 0;
};

using ShortcutId = std::uint64_t;   // 0: none

/* A key's name ("enter", "a", "page_up"; "" for one without), and the key of a name. */
const char *key_name(Key key) noexcept;
Key key_named(std::string_view name) noexcept;
/* "ctrl+shift+z" into a shortcut's keys; "ctrl", "cmd" and "primary" are mod_primary. False when
   that names no keys. */
bool parse_shortcut(std::string_view keys, Shortcut &out) noexcept;

/* What a program does on its shortcuts. It must outlive them. */
class ShortcutDelegate {
public:
    virtual ~ShortcutDelegate() = default;
    /* The keys were pressed (or repeat) in the window. False: not now; the next
       shortcut for them is asked, and in the end the key goes on. */
    virtual bool shortcut(ShortcutId id, const Shortcut &shortcut, WindowId window) = 0;
};

class Shortcuts {
public:
    /* 0 when it names no key. Of two alike, the one added last is asked first. */
    ShortcutId add(const Shortcut &shortcut, ShortcutDelegate &delegate);
    bool remove(ShortcutId id);
    void clear() noexcept { all_.clear(); }
    /* Counts those whose scope is gone until the next key is looked up. */
    std::size_t size() const noexcept { return all_.size(); }

    /* Runs the one for a key_down event, with the focus on `focus` (null: nowhere).
       Whether one took it. Router::handle calls this. */
    bool run(const Tree &tree, const Control *focus, const Event &event);

    /* Whether the shortcut's keys are the event's. */
    static bool matches(const Shortcut &shortcut, const Event &event) noexcept;

private:
    struct Entry {
        ShortcutId id = 0;
        Shortcut shortcut;
        ShortcutDelegate *delegate = nullptr;
    };
    Vector<Entry> all_;
    ShortcutId last_ = 0;
};

}  // namespace finlet

#endif
