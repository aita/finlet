#include "finlet/shortcut.hpp"

#include <algorithm>
#include <iterator>

namespace finlet {

namespace {
constexpr const char *key_names[] = {
    "", "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w",
    "x", "y", "z", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "enter", "escape", "backspace", "tab", "space", "-", "=",
    "[", "]", "\\", ";", "'", "`", ",", ".", "/", "caps_lock", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10",
    "f11", "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23", "f24", "print_screen",
    "scroll_lock", "pause", "insert", "home", "page_up", "delete", "end", "page_down", "right", "left", "down", "up"};
static_assert(std::size(key_names) == static_cast<std::size_t>(Key::up) + 1);
}  // namespace

const char *key_name(Key key) noexcept {
    if (key == Key::kp_enter) return "enter";
    return static_cast<std::size_t>(key) < std::size(key_names) ? key_names[static_cast<std::size_t>(key)] : "";
}
Key key_named(std::string_view name) noexcept {
    for (std::size_t i = 1; i < std::size(key_names); ++i)
        if (name == key_names[i]) return static_cast<Key>(i);
    return Key::unknown;
}

bool parse_shortcut(std::string_view keys, Shortcut &out) noexcept {
    // The last part is the key: "+" itself in "ctrl++".
    const std::size_t cut = keys.ends_with('+') ? keys.size() - 1 : keys.rfind('+') + 1;
    if (cut > 0 && keys[cut - 1] != '+') return false;
    std::string_view held = keys.substr(0, cut);
    const std::string_view last = keys.substr(cut);
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return (x >= 'A' && x <= 'Z' ? static_cast<char>(x + 32) : x) == y;
               });
    };
    out = {};
    while (!held.empty()) {
        const std::size_t end = held.find('+');
        const std::string_view name = held.substr(0, end);
        held.remove_prefix(end + 1);
        if (same(name, "ctrl") || same(name, "cmd") || same(name, "primary")) out.mods |= mod_primary;
        else if (same(name, "shift")) out.mods |= mod_shift;
        else if (same(name, "alt")) out.mods |= mod_alt;
        else if (same(name, "super")) out.mods |= mod_super;
        else return false;
    }
    if (last.empty()) return false;
    // One character, of one to four bytes.
    const auto first = static_cast<unsigned char>(last[0]);
    const std::size_t length = first < 0x80 ? 1 : first < 0xC0 ? 0 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
    if (length == last.size()) {
        char32_t c = length == 1 ? first : first & (0x7Fu >> length);
        for (std::size_t i = 1; i < length; ++i) c = c << 6 | (static_cast<unsigned char>(last[i]) & 0x3Fu);
        out.character = c >= U'A' && c <= U'Z' ? c + 32 : c;
        return true;
    }
    for (std::size_t i = 1; i < std::size(key_names); ++i)
        if (same(last, key_names[i])) out.key = static_cast<Key>(i);
    return out.key != Key::unknown;
}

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
