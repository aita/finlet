/*
 * What the platforms of Linux and the BSDs share, X11's and Wayland's: the queue of events, the
 * clock, waking the loop, keys, the desktop's dialogs and links, and file:// links. The fonts are
 * in platform_linux.cpp too.
 */
#ifndef FINLET_WINDOW_LINUX_HPP
#define FINLET_WINDOW_LINUX_HPP

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "finlet/window.hpp"

namespace finlet::desktop {

/* A physical key by the kernel's code (evdev). */
Key key_of(unsigned code) noexcept;
/* The modifiers that a key is itself: an event's state is the one before it. */
std::uint16_t modifier_of(Key k) noexcept;
void add_utf8(std::string &out, char32_t c);
/* The paths of the file:// links in a text/uri-list, each on a line. */
std::string paths_of(std::string_view links);

class System : public WindowSystem {
public:
    bool poll(Event &out) override;
    double now() const override;
    /* (Neither keeps a program from its loop.) */
    void set_frame(Frame, void *) override {}
    Vector<std::string> ask_files(const FileDialog &dialog) override;
    bool open_url(std::string_view url) override;
    void wake() override;

    static bool any() noexcept { return any_; }

protected:
    System();
    ~System() override;

    /* Handles what the system sent, until there is an event, or `all` of it. */
    virtual void take(bool all) = 0;
    /* Sleeps until the system sends something, or `file` can be read; at most `seconds` (below 0:
       no limit). Without a file (-1) `wake` ends it too. */
    virtual void sleep(double seconds, int file) = 0;

    /* The time on our clock of an event at `ms` on the server's, which wraps; 0: now. */
    double time_of(std::uint32_t ms);
    Event event_of(WindowId window, EventType type, std::uint32_t ms = 0);
    void forget_events(WindowId window);

    int wake_[2] = {-1, -1};
    Vector<Event> events_;
    std::size_t read_ = 0;    // events_ before it were given

private:
    std::optional<std::string> answer_of(const Vector<std::string> &command);

    static inline bool any_ = false;
    double behind_ = 1.0e300, wrapped_ = 0.0;
    std::uint32_t last_ms_ = 0;
};

/* system_ui_fonts, or only the first of them, which has the Latin letters. */
Vector<SystemFont> ui_fonts(bool all);

/* Null where there is no server of the kind. */
std::unique_ptr<WindowSystem> make_x11();
std::unique_ptr<WindowSystem> make_wayland();

}  // namespace finlet::desktop

#endif
