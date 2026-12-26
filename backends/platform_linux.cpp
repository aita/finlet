// What the platforms of Linux and the BSDs share, and the choice between them.
#include "platform_linux.hpp"

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <iterator>
#include <utility>

namespace finlet {

namespace desktop {

Key key_of(unsigned code) noexcept {
    static constexpr Key plain[] = {
        Key::unknown, Key::escape, Key::digit1, Key::digit2, Key::digit3, Key::digit4, Key::digit5, Key::digit6,
        Key::digit7, Key::digit8, Key::digit9, Key::digit0, Key::minus, Key::equals, Key::backspace, Key::tab,
        Key::q, Key::w, Key::e, Key::r, Key::t, Key::y, Key::u, Key::i, Key::o, Key::p, Key::left_bracket,
        Key::right_bracket, Key::enter, Key::left_ctrl, Key::a, Key::s, Key::d, Key::f, Key::g, Key::h, Key::j,
        Key::k, Key::l, Key::semicolon, Key::apostrophe, Key::grave, Key::left_shift, Key::backslash, Key::z,
        Key::x, Key::c, Key::v, Key::b, Key::n, Key::m, Key::comma, Key::period, Key::slash, Key::right_shift,
        Key::kp_multiply, Key::left_alt, Key::space, Key::caps_lock, Key::f1, Key::f2, Key::f3, Key::f4, Key::f5,
        Key::f6, Key::f7, Key::f8, Key::f9, Key::f10, Key::num_lock, Key::scroll_lock, Key::kp_7, Key::kp_8,
        Key::kp_9, Key::kp_minus, Key::kp_4, Key::kp_5, Key::kp_6, Key::kp_plus, Key::kp_1, Key::kp_2, Key::kp_3,
        Key::kp_0, Key::kp_period, Key::unknown, Key::lang2, Key::backslash, Key::f11, Key::f12,
        Key::international1, Key::unknown, Key::unknown, Key::international4, Key::international2,
        Key::international5, Key::unknown, Key::kp_enter, Key::right_ctrl, Key::kp_divide, Key::print_screen,
        Key::right_alt, Key::unknown, Key::home, Key::up, Key::page_up, Key::left, Key::right, Key::end, Key::down,
        Key::page_down, Key::insert, Key::delete_};
    static_assert(std::size(plain) == 112);
    if (code < std::size(plain)) return plain[code];
    if (code >= 183 && code <= 194) return static_cast<Key>(static_cast<unsigned>(Key::f13) + code - 183);
    switch (code) {
    case 119: return Key::pause;
    case 122: return Key::lang1;
    case 123: return Key::lang2;
    case 124: return Key::international3;
    case 125: return Key::left_super;
    case 126: return Key::right_super;
    case 127: return Key::application;
    default: return Key::unknown;
    }
}

std::uint16_t modifier_of(Key k) noexcept {
    switch (k) {
    case Key::left_shift: case Key::right_shift: return mod_shift;
    case Key::left_ctrl: case Key::right_ctrl: return mod_ctrl | mod_primary;
    case Key::left_alt: return mod_alt;
    case Key::left_super: case Key::right_super: return mod_super;
    default: return mod_none;
    }
}

void add_utf8(std::string &out, char32_t c) {
    auto put = [&out](char32_t byte) { out += static_cast<char>(byte); };
    if (c < 0x80) return put(c);
    if (c < 0x800) return put(0xC0 | c >> 6), put(0x80 | (c & 63));
    if (c < 0x10000) return put(0xE0 | c >> 12), put(0x80 | (c >> 6 & 63)), put(0x80 | (c & 63));
    put(0xF0 | c >> 18), put(0x80 | (c >> 12 & 63)), put(0x80 | (c >> 6 & 63)), put(0x80 | (c & 63));
}

/* The path of a file:// link, or nothing. */
static std::string path_of(std::string_view link) {
    if (!link.starts_with("file://")) return {};
    link.remove_prefix(7);
    const std::size_t slash = link.find('/');    // (after the name of this computer, if it is there)
    if (slash == link.npos) return {};
    link.remove_prefix(slash);
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
    std::string out;
    for (std::size_t i = 0; i < link.size(); ++i) {
        if (link[i] == '%' && i + 2 < link.size() && digit(link[i + 1]) >= 0 && digit(link[i + 2]) >= 0) {
            out += static_cast<char>(digit(link[i + 1]) * 16 + digit(link[i + 2]));
            i += 2;
        } else {
            out += link[i];
        }
    }
    return out.find('\n') == out.npos && out.find('\0') == out.npos ? out : std::string();
}

std::string paths_of(std::string_view links) {
    std::string paths;
    for (std::string_view rest = links; !rest.empty();) {
        const std::size_t end = std::min(rest.find_first_of("\r\n"), rest.size());
        if (std::string path = path_of(rest.substr(0, end)); !path.empty()) paths += (paths.empty() ? "" : "\n") + path;
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return paths;
}

// ---- the loop ----

System::System() {
    any_ = true;
    if (pipe(wake_) != 0) wake_[0] = wake_[1] = -1;
    for (int f : wake_) {
        fcntl(f, F_SETFL, O_NONBLOCK);
        fcntl(f, F_SETFD, FD_CLOEXEC);
    }
}
System::~System() {
    for (int f : wake_)
        if (f >= 0) close(f);
    any_ = false;
}

double System::now() const {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1.0e-9;
}

/* What came with the least delay tells how the clocks differ. */
double System::time_of(std::uint32_t ms) {
    const double here = now();
    if (ms == 0) return here;
    if (ms < last_ms_ && last_ms_ - ms > 0x80000000u) wrapped_ += 4294967.296;    // (after 49 days)
    last_ms_ = ms;
    double there = wrapped_ + static_cast<double>(ms) * 0.001;
    behind_ = std::min(behind_, here - there);
    return there + behind_;
}

Event System::event_of(WindowId window, EventType type, std::uint32_t ms) {
    Event e;
    e.type = type;
    e.window = window;
    e.time = time_of(ms);
    return e;
}

bool System::poll(Event &out) {
    if (read_ == events_.size()) {
        events_.clear();
        read_ = 0;
        take(false);
        if (events_.empty()) return false;
    }
    out = std::move(events_[read_++]);
    return true;
}

void System::forget_events(WindowId window) {
    events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(read_));
    read_ = 0;
    std::erase_if(events_, [window](const Event &e) { return e.window == window; });
}

void System::wake() {
    const char one = 1;
    // (Full, it wakes the loop anyhow.)
    [[maybe_unused]] ssize_t n = write(wake_[1], &one, 1);
}

// ---- other programs ----

static bool on_path(const char *program) {
    const char *all = std::getenv("PATH");
    for (std::string_view rest = all ? all : ""; !rest.empty();) {
        std::size_t colon = rest.find(':');
        std::string path(rest.substr(0, colon));
        rest = colon == std::string_view::npos ? std::string_view() : rest.substr(colon + 1);
        if (!path.empty() && access((path + "/" + program).c_str(), X_OK) == 0) return true;
    }
    return false;
}

/* Starts one, with what it writes going to `out` where that is not -1. As a grandchild nobody has
   to wait for (`alone`), or as a child, whose number this gives. -1 when it could not. */
static pid_t start(const Vector<std::string> &command, int out, bool alone) {
    Vector<char *> arguments;    // (made before the fork: after it, only simple calls are safe)
    for (const std::string &s : command) arguments.push_back(const_cast<char *>(s.c_str()));
    arguments.push_back(nullptr);
    pid_t child = fork();
    if (child != 0) {
        if (alone && child > 0)
            while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
        return child;
    }
    if (alone) {
        setsid();
        if (fork() != 0) _exit(0);
    }
    if (out >= 0) dup2(out, 1);
    execvp(arguments[0], arguments.data());
    _exit(127);
}

bool System::open_url(std::string_view url) {
    if (!is_link(url) || !on_path("xdg-open")) return false;
    return start({"xdg-open", std::string(url)}, -1, true) > 0;
}

/* What such a program answers; none if the user gave up. Until then the windows take no input, but
   the system sees that the program lives. */
std::optional<std::string> System::answer_of(const Vector<std::string> &command) {
    int out[2];
    if (pipe(out) != 0) return std::nullopt;
    for (int f : out) fcntl(f, F_SETFD, FD_CLOEXEC);
    const pid_t child = start(command, out[1], false);
    close(out[1]);
    std::string answer;
    for (bool open = child > 0; open;) {
        sleep(-1.0, out[0]);
        const std::size_t had = events_.size();
        take(true);
        for (std::size_t i = had; i < events_.size();) {
            const EventType t = events_[i].type;
            const bool input = t == EventType::pointer_down || t == EventType::key_down || t == EventType::text ||
                               t == EventType::wheel || t == EventType::window_close;
            if (input) events_.erase(events_.begin() + static_cast<std::ptrdiff_t>(i));
            else ++i;
        }
        pollfd file{out[0], POLLIN, 0};
        if (::poll(&file, 1, 0) <= 0) continue;
        char some[512];
        const ssize_t n = read(out[0], some, sizeof some);
        if (n > 0) answer.append(some, static_cast<std::size_t>(n));
        else open = n < 0 && errno == EINTR;
    }
    close(out[0]);
    int status = 0;
    if (child > 0)
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    while (!answer.empty() && answer.back() == '\n') answer.pop_back();
    if (child <= 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) return std::nullopt;
    return answer;
}

/* The desktop's own dialog, by the program that shows it: GNOME's zenity or KDE's kdialog. */
Vector<std::string> System::ask_files(const FileDialog &dialog) {
    using Ask = FileDialog::Ask;
    const bool save = dialog.ask == Ask::save, folder = dialog.ask == Ask::folder, several = dialog.ask == Ask::open_several;
    const char *desktop = std::getenv("XDG_CURRENT_DESKTOP");
    bool kde = desktop && std::string_view(desktop).find("KDE") != std::string_view::npos;
    if (!on_path(kde ? "kdialog" : "zenity")) kde = !kde;
    if (!on_path(kde ? "kdialog" : "zenity")) return {};
    std::string filters, name(dialog.folder);
    if (!name.empty() && name.back() != '/') name += '/';    // (or zenity takes it for a file)
    if (save) name += dialog.file_name;
    auto spaced = [](std::string_view patterns) {
        std::string s(patterns);
        std::replace(s.begin(), s.end(), ';', ' ');
        return s;
    };
    for (;;) {
        Vector<std::string> command;
        if (kde) {
            filters.clear();
            for (const FileFilter &f : dialog.filters)
                filters += (filters.empty() ? "" : "\n") + std::string(f.name) + " (" + spaced(f.patterns) + ")";
            command = {"kdialog", save ? "--getsavefilename" : folder ? "--getexistingdirectory" : "--getopenfilename",
                       name.empty() ? "." : name};
            if (!filters.empty() && !folder) command.push_back(filters);
            if (several) command.insert(command.end(), {"--multiple", "--separate-output"});
            if (!dialog.title.empty()) command.insert(command.begin() + 1, {"--title", std::string(dialog.title)});
        } else {
            command = {"zenity", "--file-selection"};
            // (zenity 3 replaces a file without asking otherwise; 4 always asks.)
            if (folder) command.push_back("--directory");
            if (several) command.insert(command.end(), {"--multiple", "--separator=\n"});
            if (save) command.insert(command.end(), {"--save", "--confirm-overwrite"});
            if (!dialog.title.empty()) command.push_back("--title=" + std::string(dialog.title));
            if (!name.empty()) command.push_back("--filename=" + name);
            if (!folder)
                for (const FileFilter &f : dialog.filters)
                    command.push_back("--file-filter=" + std::string(f.name) + " | " + spaced(f.patterns));
        }
        std::optional<std::string> answer = answer_of(command);
        if (!answer || answer->empty()) return {};
        if (several) {
            Vector<std::string> all;
            for (std::size_t at = 0; at < answer->size();) {
                const std::size_t end = std::min(answer->find('\n', at), answer->size());
                if (end > at) all.push_back(answer->substr(at, end - at));
                at = end + 1;
            }
            return all;
        }
        const std::size_t slash = answer->rfind('/');
        if (!save || dialog.extension.empty() ||
            answer->find('.', slash == std::string::npos ? 0 : slash) != std::string::npos)
            return {*answer};
        *answer += "." + std::string(dialog.extension);
        if (access(answer->c_str(), F_OK) != 0) return {*answer};
        // The dialog did not know this name, so nobody has asked yet.
        const std::string ask = "\"" + answer->substr(answer->rfind('/') + 1) + "\" exists already. Replace it?";
        if (kde) command = {"kdialog", "--warningyesno", ask};
        else command = {"zenity", "--question", "--no-markup", "--text=" + ask};
        if (answer_of(command)) return {*answer};
        name = std::move(*answer);
    }
}

}  // namespace desktop

namespace {

// ---- fonts ----

/* fontconfig, which knows the system's fonts and the user's choice among them. */
struct Fontconfig {
    struct Config;
    struct Pattern;
#define FINLET_FONTCONFIG(X)                                                   \
    X(Config *, FcInitLoadConfigAndFonts, ())                                  \
    X(void, FcConfigDestroy, (Config *))                                       \
    X(Pattern *, FcNameParse, (const unsigned char *))                         \
    X(int, FcConfigSubstitute, (Config *, Pattern *, int))                     \
    X(Pattern *, FcFontMatch, (Config *, Pattern *, int *))                    \
    X(int, FcPatternGetString, (const Pattern *, const char *, int, unsigned char **)) \
    X(int, FcPatternGetInteger, (const Pattern *, const char *, int, int *))   \
    X(void, FcPatternDestroy, (Pattern *))
#define X(result, name, parameters) result(*name) parameters = nullptr;
    FINLET_FONTCONFIG(X)
#undef X
    Config *config = nullptr;

    Fontconfig() {
        void *library = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
        bool all = true;
#define X(result, name, parameters)                                       \
    name = reinterpret_cast<result(*) parameters>(dlsym(library, #name)); \
    all = all && name;
        FINLET_FONTCONFIG(X)
#undef X
        if (all) config = FcInitLoadConfigAndFonts();
    }
    ~Fontconfig() {
        if (config) FcConfigDestroy(config);
    }
    Fontconfig(const Fontconfig &) = delete;
    Fontconfig &operator=(const Fontconfig &) = delete;

    /* The file of the font for a pattern, and its face there. */
    std::pair<std::string, int> find(const char *what) {
        std::pair<std::string, int> out;
        if (!config) return out;
        // (Said here, since FcDefaultSubstitute would load the configuration once more, and keep it.)
        const std::string pattern = std::string(what) + ":slant=0:weight=80:width=100";
        Pattern *p = FcNameParse(reinterpret_cast<const unsigned char *>(pattern.c_str()));
        if (!p) return out;
        FcConfigSubstitute(config, p, 0);
        int result = 0;
        if (Pattern *m = FcFontMatch(config, p, &result)) {
            unsigned char *file = nullptr;
            int face = 0;
            if (FcPatternGetString(m, "file", 0, &file) == 0 && file) out.first = reinterpret_cast<const char *>(file);
            // (Above 16 bits: an instance of a variable font.)
            if (FcPatternGetInteger(m, "index", 0, &face) == 0) out.second = face & 0xFFFF;
            FcPatternDestroy(m);
        }
        FcPatternDestroy(p);
        return out;
    }
};

Vector<std::uint8_t> read_font(const std::string &path) {
    Vector<std::uint8_t> out;
    int f = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (f < 0) return out;
    const off_t size = lseek(f, 0, SEEK_END);
    if (size > 0 && size < (off_t{1} << 30) && lseek(f, 0, SEEK_SET) == 0) {
        out.resize(static_cast<std::size_t>(size));
        std::size_t have = 0;
        while (have < out.size()) {
            const ssize_t n = read(f, out.data() + have, out.size() - have);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            have += static_cast<std::size_t>(n);
        }
        if (have != out.size()) out.clear();
    }
    close(f);
    return out;
}

/* The fonts for some patterns, each once. */
Vector<SystemFont> fonts_for(std::span<const char *const> patterns, const char *otherwise) {
    Vector<SystemFont> out;
    Vector<std::pair<std::string, int>> known;
    Fontconfig config;
    for (const char *p : patterns) {
        std::pair<std::string, int> f = config.find(p);
        if (f.first.empty() || std::find(known.begin(), known.end(), f) != known.end()) continue;
        known.push_back(f);
        if (Vector<std::uint8_t> file = read_font(f.first); !file.empty()) out.push_back({std::move(file), f.second});
    }
    if (out.empty())
        if (Vector<std::uint8_t> file = read_font(otherwise); !file.empty()) out.push_back({std::move(file), 0});
    return out;
}

}  // namespace

/* X11 where a server answers, as Wayland's desktops have one too (XWayland), else Wayland. The
   environment variable FINLET_WINDOWS says it otherwise: "wayland" or "x11", and no other. */
std::unique_ptr<WindowSystem> make_window_system() {
    if (desktop::System::any()) return nullptr;
    const char *v = std::getenv("FINLET_WINDOWS");
    const std::string_view wanted = v ? v : "";
    if (wanted == "wayland") return desktop::make_wayland();
    std::unique_ptr<WindowSystem> system = desktop::make_x11();
    if (system || wanted == "x11") return system;
    return desktop::make_wayland();
}

Vector<SystemFont> system_ui_fonts() { return desktop::ui_fonts(true); }
Vector<SystemFont> desktop::ui_fonts(bool all) {
    constexpr const char *dejavu = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
    // Han characters look as the user's language writes them.
    std::string_view language;
    for (const char *name : {"LC_ALL", "LC_CTYPE", "LANG"})
        if (const char *v = std::getenv(name); v && *v && language.empty()) language = v;
    const char *ja = "sans-serif:lang=ja", *zh = "sans-serif:lang=zh-cn", *ko = "sans-serif:lang=ko";
    Vector<const char *> patterns{"sans-serif:lang=en"};
    if (!all) return fonts_for(patterns, dejavu);
    if (language.starts_with("zh")) patterns.insert(patterns.end(), {zh, ja, ko});
    else if (language.starts_with("ko")) patterns.insert(patterns.end(), {ko, ja, zh});
    else patterns.insert(patterns.end(), {ja, zh, ko});
    patterns.push_back("sans-serif:charset=2713 25b6 2192");    // symbols
    return fonts_for(patterns, dejavu);
}

GlyphSource *system_glyphs() { return nullptr; }
std::optional<SystemFont> system_styled_font(bool bold, bool italic) {
    // (Fontconfig answers with the nearest it has, which may be the usual one.)
    Fontconfig config;
    const auto f = config.find(bold ? italic ? "sans-serif:lang=en:bold:italic" : "sans-serif:lang=en:bold" : "sans-serif:lang=en:italic");
    if (f.first.empty() || f == config.find("sans-serif:lang=en")) return std::nullopt;
    Vector<std::uint8_t> file = read_font(f.first);
    if (file.empty()) return std::nullopt;
    return SystemFont{std::move(file), f.second};
}
std::optional<SystemFont> system_monospace_font() {
    constexpr const char *pattern[] = {"monospace:lang=en"};
    Vector<SystemFont> found = fonts_for(pattern, "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf");
    if (found.empty()) return std::nullopt;
    return std::move(found.front());
}

}  // namespace finlet
