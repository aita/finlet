#include "finlet/shortcut.hpp"

#include <algorithm>

namespace finlet {

namespace {

char32_t lower(char32_t c) noexcept { return c >= U'A' && c <= U'Z' ? c + 32 : c; }

/* What a key types on a US layout, or 0. */
char32_t us_character(Key k) noexcept {
    const auto from = [k](Key first) { return static_cast<char32_t>(static_cast<int>(k) - static_cast<int>(first)); };
    if (k >= Key::a && k <= Key::z) return U'a' + from(Key::a);
    if (k >= Key::digit0 && k <= Key::digit9) return U'0' + from(Key::digit0);
    if (k >= Key::minus && k <= Key::slash) {
        switch (k) {
        case Key::minus: return U'-';
        case Key::equals: return U'=';
        case Key::left_bracket: return U'[';
        case Key::right_bracket: return U']';
        case Key::backslash: return U'\\';
        case Key::semicolon: return U';';
        case Key::apostrophe: return U'\'';
        case Key::grave: return U'`';
        case Key::comma: return U',';
        case Key::period: return U'.';
        case Key::slash: return U'/';
        default: return 0;
        }
    }
    return 0;
}

bool same_mods(std::uint16_t want, std::uint16_t held) noexcept {
    const auto plain = [](int m) { return static_cast<std::uint16_t>(m & ~mod_primary); };
    if (!(want & mod_primary)) return want == plain(held);
    if (!(held & mod_primary)) return false;
    // The primary one is Ctrl or Command: the event names that too.
    return ((held & mod_ctrl) && (plain(want) | mod_ctrl) == plain(held)) ||
           ((held & mod_super) && (plain(want) | mod_super) == plain(held));
}

}  // namespace

bool Shortcuts::matches(const Shortcut &s, const Event &e) noexcept {
    if (!same_mods(s.mods, e.mods)) return false;
    if (s.character == 0) return s.key != Key::unknown && s.key == e.key;
    const char32_t typed = e.codepoint != 0 && e.codepoint < 128 ? e.codepoint : us_character(e.key);
    return lower(s.character) == lower(typed) || s.character == e.codepoint;
}

ShortcutId Shortcuts::add(const Shortcut &shortcut, ShortcutDelegate &delegate) {
    if (shortcut.character == 0 && shortcut.key == Key::unknown) return 0;
    all_.push_back({++last_, shortcut, &delegate});
    return last_;
}

bool Shortcuts::remove(ShortcutId id) {
    return std::erase_if(all_, [&](const Entry &e) { return e.id == id; }) > 0;
}

bool Shortcuts::run(const Tree &tree, const Control *focus, const Event &event) {
    std::erase_if(all_, [&](const Entry &e) { return !e.shortcut.scope.none() && !tree.get(e.shortcut.scope); });
    // (By id: a shortcut may add and remove others, and destroy controls.)
    Vector<ShortcutId> found;
    const auto collect = [&](ControlId scope) {
        for (std::size_t i = all_.size(); i-- > 0;)
            if (all_[i].shortcut.scope == scope && matches(all_[i].shortcut, event)) found.push_back(all_[i].id);
    };
    for (const Control *c = focus; c; c = c->parent())
        if (!c->disabled()) collect(c->id());
    collect({});
    for (ShortcutId id : found) {
        const auto at = std::find_if(all_.begin(), all_.end(), [&](const Entry &e) { return e.id == id; });
        if (at == all_.end()) continue;
        const Entry e = *at;
        if (!e.shortcut.scope.none() && !tree.get(e.shortcut.scope)) continue;
        if (e.delegate->shortcut(id, e.shortcut, event.window)) return true;
    }
    return false;
}

}  // namespace finlet
