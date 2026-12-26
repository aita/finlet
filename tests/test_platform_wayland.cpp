// Wayland's windows, before a compositor that is in this file: a thread that speaks the protocol
// over a socket and shows nothing. So the tests need no desktop, and can play the user.
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "check.hpp"
#include "finlet/window.hpp"
#include "wayland.hpp"

using namespace finlet;
namespace wl = finlet::wayland;

namespace {

using Id = std::uint32_t;

/* A keyboard of a few keys: a, b, e, an accent that waits for its letter, Enter, Shift and Control. */
constexpr const char keymap[] = R"(xkb_keymap {
xkb_keycodes "few" { minimum = 8; maximum = 255;
    <A> = 38; <B> = 56; <E> = 26; <ACC> = 48; <RET> = 36; <SH> = 50; <CT> = 37; };
xkb_types "few" {
    virtual_modifiers None;
    type "ONE_LEVEL" { modifiers = none; map[none] = Level1; level_name[Level1] = "Any"; };
    type "TWO_LEVEL" { modifiers = Shift; map[none] = Level1; map[Shift] = Level2;
                       level_name[Level1] = "Base"; level_name[Level2] = "Shift"; };
};
xkb_compatibility "few" { interpret.repeat = False; };
xkb_symbols "few" {
    key <A> { type = "TWO_LEVEL", [ a, A ] };
    key <B> { type = "TWO_LEVEL", [ b, B ] };
    key <E> { type = "TWO_LEVEL", [ e, E ] };
    key <ACC> { type = "ONE_LEVEL", [ dead_acute ] };
    key <RET> { type = "ONE_LEVEL", [ Return ] };
    key <SH> { type = "ONE_LEVEL", repeat = no, [ Shift_L ] };
    key <CT> { type = "ONE_LEVEL", repeat = no, [ Control_L ] };
    modifier_map Shift { <SH> };
    modifier_map Control { <CT> };
};
};)";

struct Value {
    std::uint32_t u = 0;
    std::string s;
    bool null = false;
    int file = -1;
    std::vector<std::uint32_t> array;
    Value(std::uint32_t v) : u(v) {}                                     // NOLINT
    Value(int v) : u(static_cast<std::uint32_t>(v)) {}                   // NOLINT
    Value(double v) : Value(static_cast<int>(std::lround(v * 256.0))) {}    // NOLINT (a fixed)
    Value(const char *v) : s(v ? v : ""), null(!v) {}                    // NOLINT
    Value(std::vector<std::uint32_t> v) : array(std::move(v)) {}         // NOLINT
    static Value of_file(int f) {
        Value v(0);
        v.file = f;
        return v;
    }
    int i() const { return static_cast<int>(u); }
};

struct Call {
    Id object = 0;
    std::string what;    // "wl_surface.commit"
    std::vector<Value> with;
};

/* What a compositor of a kind has, by the names of its globals. */
struct Kind {
    std::map<std::string, int> globals{{"wl_compositor", 6}, {"wl_subcompositor", 1}, {"wl_shm", 1}, {"xdg_wm_base", 6},
                                       {"wl_seat", 9}, {"wl_output", 4}, {"wl_data_device_manager", 3}};
    bool draws_frames = false;
    int output_scale = 1;
    std::uint32_t devices = 7;
    Kind &with(const char *name, int version = 1) {
        globals[name] = version;
        return *this;
    }
    Kind &without(const char *name) {
        globals.erase(name);
        return *this;
    }
};

class Compositor {
public:
    explicit Compositor(Kind kind) : kind_(std::move(kind)) {
        int ends[2];
        CHECK(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) == 0);
        socket_ = ends[0];
        fcntl(ends[1], F_SETFD, 0);
        setenv("WAYLAND_SOCKET", std::to_string(ends[1]).c_str(), 1);
        CHECK(pipe2(stop_, O_CLOEXEC) == 0);
        objects_[1] = {nullptr, 1};
        thread_ = std::thread([this] { run(); });
    }
    ~Compositor() {
        go_away();
        for (Call &c : calls)
            for (Value &v : c.with)
                if (v.file >= 0) close(v.file);
        close(stop_[0]);
        close(stop_[1]);
    }
    void go_away() {
        if (thread_.joinable()) {
            CHECK(write(stop_[1], "", 1) == 1);
            thread_.join();
        }
        if (socket_ >= 0) close(std::exchange(socket_, -1));
    }

    std::mutex lock;             // over all that follows
    std::vector<Call> calls;
    std::map<std::string, std::string> offered;    // what `receive` is answered with, by kind
    int slide = 0;               // popups are moved so far to the left
    std::string problem;         // of the first request that was wrong

    int count(std::string_view what) {
        const std::lock_guard<std::mutex> l(lock);
        return static_cast<int>(std::count_if(calls.begin(), calls.end(), [&](const Call &c) { return c.what == what; }));
    }
    /* The last such request. (Object 0 if there was none.) */
    Call last(std::string_view what) {
        const std::lock_guard<std::mutex> l(lock);
        for (std::size_t i = calls.size(); i-- > 0;)
            if (calls[i].what == what) return calls[i];
        return {0, "", std::vector<Value>(8, Value(0))};
    }
    void forget_calls() {
        const std::lock_guard<std::mutex> l(lock);
        std::erase_if(calls, [](const Call &c) {
            return std::none_of(c.with.begin(), c.with.end(), [](const Value &v) { return v.file >= 0; });
        });
    }
    /* The nth object of the interface that is there. */
    Id object(std::string_view interface, int nth = 0) {
        const std::lock_guard<std::mutex> l(lock);
        return find(interface, nth);
    }
    std::uint32_t serial() { return ++serial_; }

    void event(Id to, std::uint32_t number, std::vector<Value> with = {}) {
        const std::lock_guard<std::mutex> l(lock);
        send(to, number, with);
    }
    /* A new object in an event. */
    Id offer(const wl::Interface &i, std::uint32_t version) {
        const std::lock_guard<std::mutex> l(lock);
        objects_[next_] = {&i, version};
        return next_++;
    }
    /* A size, or 0 for the window's choice, and states by their numbers. */
    void configure(Id toplevel, int width, int height, std::vector<std::uint32_t> states = {}) {
        const std::lock_guard<std::mutex> l(lock);
        send(toplevel, wl::toplevel::configure, {width, height, std::move(states)});
        send(objects_[toplevel].parent, wl::xdg_surface::configure, {++serial_});
    }

private:
    struct Object {
        const wl::Interface *interface = nullptr;
        std::uint32_t version = 1;
        Id parent = 0;       // of a role its xdg_surface, of that its wl_surface
        Id role = 0;
        bool shown = false;
        int box[6] = {};     // of a positioner: size, anchor, offset
    };

    Id find(std::string_view interface, int nth = 0) {
        for (const auto &[id, o] : objects_)
            if (o.interface && o.interface->name == interface && nth-- == 0) return id;
        return 0;
    }
    void wrong(const std::string &what) {
        if (problem.empty()) problem = what;
    }

    void run() {
        std::string got;
        for (;;) {
            pollfd files[] = {{socket_, POLLIN, 0}, {stop_[0], POLLIN, 0}};
            ::poll(files, 2, -1);
            if (files[1].revents) return;
            char data[4096];
            alignas(cmsghdr) char control[CMSG_SPACE(28 * sizeof(int))];
            iovec part{data, sizeof data};
            msghdr m{};
            m.msg_iov = &part;
            m.msg_iovlen = 1;
            m.msg_control = control;
            m.msg_controllen = sizeof control;
            const ssize_t n = recvmsg(socket_, &m, MSG_CMSG_CLOEXEC);
            if (n <= 0) return;
            for (cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
                for (std::size_t at = 0; c->cmsg_type == SCM_RIGHTS && CMSG_LEN(at + sizeof(int)) <= c->cmsg_len; at += sizeof(int)) {
                    int file = -1;
                    std::memcpy(&file, CMSG_DATA(c) + at, sizeof file);
                    files_.push_back(file);
                }
            got.append(data, static_cast<std::size_t>(n));
            const std::lock_guard<std::mutex> l(lock);
            while (got.size() >= 8) {
                std::uint32_t head[2];
                std::memcpy(head, got.data(), 8);
                const std::size_t size = head[1] >> 16;
                if (got.size() < size) break;
                std::vector<std::uint32_t> words(size / 4 - 2);
                if (!words.empty()) std::memcpy(words.data(), got.data() + 8, size - 8);
                got.erase(0, size);
                request(head[0], head[1] & 0xFFFF, words);
            }
        }
    }

    void request(Id id, std::uint32_t number, const std::vector<std::uint32_t> &words) {
        if (id == 1) {
            if (number == 0) {    // sync
                objects_[words[0]] = {&wl::callback::interface, 1};
                send(words[0], wl::callback::done, {++serial_});
                gone(words[0]);
            } else {
                objects_[words[0]] = {&wl::registry::interface, 1};
                std::uint32_t name = 1;
                for (const auto &[what, version] : kind_.globals)
                    send(words[0], wl::registry::global, {name++, what.c_str(), version});
            }
            return;
        }
        auto found = objects_.find(id);
        if (found == objects_.end() || number >= static_cast<std::uint32_t>(found->second.interface->request_count))
            return wrong("a request to object " + std::to_string(id) + ", which is not there");
        const wl::Interface &i = *found->second.interface;
        const wl::Message &message = i.requests[number];
        Call c;
        c.object = id;
        c.what = std::string(i.name) + "." + message.name;
        std::size_t at = 0;
        Id made = 0;
        for (const char *t = message.signature; *t; ++t) {
            if (*t >= '0' && *t <= '9') {
                if (static_cast<std::uint32_t>(*t - '0') > found->second.version) wrong(c.what + " is too new");
                continue;
            }
            if (*t == '?') continue;
            Value v(0);
            if (*t == 'h') {
                v.file = files_.empty() ? -1 : files_.front();
                if (!files_.empty()) files_.erase(files_.begin());
            } else if (*t == 's') {
                const std::uint32_t size = words[at++];
                v.null = size == 0;
                if (size) v.s.assign(reinterpret_cast<const char *>(words.data() + at), size - 1);
                at += (size + 3) / 4;
            } else {
                v.u = words[at++];
                if (*t == 'n') made = v.u;
                if (*t == 'o' && v.u && !objects_.count(v.u)) wrong(c.what + " with an object that is not there");
            }
            c.with.push_back(std::move(v));
        }
        calls.push_back(c);
        if (made) make(c, made, found->second.version);
        answer(c);
    }

    void make(const Call &c, Id id, std::uint32_t version) {
        static const std::map<std::string, const wl::Interface *> makes{
            {"wl_compositor.create_surface", &wl::surface::interface},
            {"wl_compositor.create_region", nullptr},
            {"wl_subcompositor.get_subsurface", &wl::subsurface::interface},
            {"wl_shm.create_pool", &wl::shm_pool::interface},
            {"wl_shm_pool.create_buffer", &wl::buffer::interface},
            {"wl_surface.frame", &wl::callback::interface},
            {"wl_seat.get_pointer", &wl::pointer::interface},
            {"wl_seat.get_keyboard", &wl::keyboard::interface},
            {"wl_seat.get_touch", &wl::touch::interface},
            {"wl_data_device_manager.create_data_source", &wl::data_source::interface},
            {"wl_data_device_manager.get_data_device", &wl::data_device::interface},
            {"xdg_wm_base.create_positioner", &wl::positioner::interface},
            {"xdg_wm_base.get_xdg_surface", &wl::xdg_surface::interface},
            {"xdg_surface.get_toplevel", &wl::toplevel::interface},
            {"xdg_surface.get_popup", &wl::popup::interface},
            {"zxdg_decoration_manager_v1.get_toplevel_decoration", &wl::decoration::interface},
            {"wp_viewporter.get_viewport", &wl::viewport::interface},
            {"wp_fractional_scale_manager_v1.get_fractional_scale", &wl::fractional_scale::interface},
            {"wp_cursor_shape_manager_v1.get_pointer", &wl::cursor_shape_device::interface},
            {"wp_cursor_shape_manager_v1.get_tablet_tool_v2", &wl::cursor_shape_device::interface},
            {"zwp_text_input_manager_v3.get_text_input", &wl::text_input::interface},
            {"zwp_tablet_manager_v2.get_tablet_seat", &wl::tablet_seat::interface},
            {"xdg_activation_v1.get_activation_token", &wl::activation_token::interface},
        };
        Object o;
        o.version = version;
        if (c.what == "wl_registry.bind") {
            for (const wl::Interface *i : wl::all_interfaces)
                if (c.with[1].s == i->name) o.interface = i;
            o.version = c.with[2].u;
        } else if (auto it = makes.find(c.what); it != makes.end()) {
            o.interface = it->second;
        }
        if (!o.interface) return wrong(c.what + " makes something unknown");
        if (o.interface == &wl::toplevel::interface || o.interface == &wl::popup::interface) o.parent = c.object;
        if (o.interface == &wl::xdg_surface::interface) o.parent = c.with[1].u;
        objects_[id] = o;
        if (o.parent) objects_[o.parent].role = id;

        if (o.interface == &wl::seat::interface) send(id, wl::seat::capabilities, {kind_.devices});
        if (o.interface == &wl::output::interface) {
            send(id, wl::output::geometry, {0, 0, 300, 200, 0, "a", "screen", 0});
            send(id, wl::output::mode, {std::uint32_t{1}, 1600, 1000, 60000});
            if (o.version >= 2) {
                send(id, wl::output::scale, {kind_.output_scale});
                send(id, wl::output::done);
            }
        }
        if (o.interface == &wl::keyboard::interface) {
            const int file = memfd_create("keymap", MFD_CLOEXEC);
            CHECK(write(file, keymap, sizeof keymap) == static_cast<ssize_t>(sizeof keymap));
            send(id, wl::keyboard::keymap, {std::uint32_t{1}, Value::of_file(file), static_cast<std::uint32_t>(sizeof keymap)});
            close(file);
            if (o.version >= 4) send(id, wl::keyboard::repeat_info, {50, 100});
        }
        if (o.interface == &wl::decoration::interface) send(id, wl::decoration::configure, {kind_.draws_frames ? 2 : 1});
        if (o.interface == &wl::popup::interface) place(id, c.with[2].u);
    }

    void place(Id popup, Id positioner) {
        const auto &b = objects_[positioner].box;
        send(popup, wl::popup::configure, {b[2] + b[4] - slide, b[3] + b[5], b[0], b[1]});
    }

    void answer(const Call &c) {
        const auto dot = c.what.find('.');
        const std::string what = c.what.substr(dot + 1);
        Object &o = objects_[c.object];
        if (c.what == "xdg_positioner.set_size") o.box[0] = c.with[0].i(), o.box[1] = c.with[1].i();
        if (c.what == "xdg_positioner.set_anchor_rect") o.box[2] = c.with[0].i(), o.box[3] = c.with[1].i();
        if (c.what == "xdg_positioner.set_offset") o.box[4] = c.with[0].i(), o.box[5] = c.with[1].i();
        if (c.what == "xdg_popup.reposition") {
            send(c.object, wl::popup::repositioned, {c.with[1]});
            place(c.object, c.with[0].u);
            send(o.parent, wl::xdg_surface::configure, {++serial_});
        }
        if (c.what == "wl_surface.commit" && o.role && !o.shown) {
            // The first one asks what to be.
            o.shown = true;
            const Id shell = o.role, role = objects_[shell].role;
            if (objects_[role].interface == &wl::toplevel::interface) send(role, wl::toplevel::configure, {0, 0, std::vector<std::uint32_t>{}});
            send(shell, wl::xdg_surface::configure, {++serial_});
        }
        if (c.what == "wl_data_offer.receive") {
            const std::string &data = offered[c.with[0].s];
            CHECK(write(c.with[1].file, data.data(), data.size()) == static_cast<ssize_t>(data.size()));
            close(c.with[1].file);
            calls.back().with[1].file = -1;
        }
        if (what == "destroy" || what == "release") gone(c.object);
    }
    void gone(Id id) {
        objects_.erase(id);
        if (id < 0xFF000000) send(1, 1, {id});    // it may be used again
    }

    void send(Id to, std::uint32_t number, const std::vector<Value> &with = {}) {
        static constexpr wl::Message display_events[] = {{"error", "ous", nullptr}, {"delete_id", "u", nullptr}};
        if (socket_ < 0) return;
        auto it = objects_.find(to);
        if (it == objects_.end()) return wrong("an event " + std::to_string(number) + " of nothing");
        const wl::Message &m = to == 1 ? display_events[number] : it->second.interface->events[number];
        std::vector<std::uint32_t> words(2);
        std::size_t at = 0;
        int file = -1;
        auto bytes = [&](const void *data, std::size_t size) {
            words.push_back(static_cast<std::uint32_t>(size));
            const std::size_t begin = words.size();
            words.resize(begin + (size + 3) / 4);
            if (size) std::memcpy(words.data() + begin, data, size);
        };
        for (const char *t = m.signature; *t; ++t) {
            if ((*t >= '0' && *t <= '9') || *t == '?') continue;
            const Value &v = with.at(at++);
            if (*t == 'h') file = v.file;
            else if (*t == 's' && v.null) words.push_back(0);
            else if (*t == 's') bytes(v.s.c_str(), v.s.size() + 1);
            else if (*t == 'a') bytes(v.array.data(), v.array.size() * 4);
            else words.push_back(v.u);
        }
        words[0] = to;
        words[1] = static_cast<std::uint32_t>(words.size() * 4) << 16 | number;
        iovec part{words.data(), words.size() * 4};
        msghdr h{};
        h.msg_iov = &part;
        h.msg_iovlen = 1;
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
        if (file >= 0) {
            h.msg_control = control;
            h.msg_controllen = sizeof control;
            cmsghdr *c = CMSG_FIRSTHDR(&h);
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            c->cmsg_len = CMSG_LEN(sizeof(int));
            std::memcpy(CMSG_DATA(c), &file, sizeof file);
        }
        sendmsg(socket_, &h, MSG_NOSIGNAL);
    }

    Kind kind_;
    int socket_ = -1, stop_[2] = {-1, -1};
    std::map<Id, Object> objects_;
    std::vector<int> files_;
    std::uint32_t serial_ = 100;
    Id next_ = 0xFF000000;
    std::thread thread_;
};

struct Fixture {
    std::unique_ptr<Compositor> c;
    std::unique_ptr<WindowSystem> system;
    std::vector<Event> all;

    explicit Fixture(Kind kind = {}, WindowDesc desc = {.title = "test", .rect = {0, 0, 300, 200}}) {
        setenv("FINLET_WINDOWS", "wayland", 1);
        setenv("LC_ALL", "C.UTF-8", 1);
        c = std::make_unique<Compositor>(std::move(kind));
        system = make_window_system();
        unsetenv("WAYLAND_SOCKET");
        if (!system) {
            void *library = dlopen("libwayland-client.so.0", RTLD_NOW);
            std::printf("  no libwayland here: not tested\n");
            CHECK(library == nullptr);
            return;
        }
        CHECK(system->open(desc));
        pump();
        all.clear();
    }
    ~Fixture() {
        system.reset();
        const std::lock_guard<std::mutex> l(c->lock);
        if (!c->problem.empty()) std::printf("  %s\n", c->problem.c_str());
        CHECK(c->problem.empty());
    }
    explicit operator bool() const { return system != nullptr; }

    void pump() {
        for (Event e; system->poll(e);) all.push_back(e);
    }
    bool until(const std::function<bool()> &done, double seconds = 3.0) {
        for (const double end = system->now() + seconds; system->now() < end;) {
            pump();
            if (done()) return true;
            system->wait(0.005);
        }
        return false;
    }
    int count(EventType type, WindowId window = 0) const {
        return static_cast<int>(
            std::count_if(all.begin(), all.end(), [&](const Event &e) { return e.type == type && e.window == window; }));
    }
    bool comes(EventType type, WindowId window = 0) {
        return until([&] { return count(type, window) > 0; });
    }
    /* That such a request comes to the compositor. */
    bool asks(const char *what, int times = 1) {
        return until([&] { return c->count(what) >= times; });
    }
    Event last(EventType type) const {
        for (std::size_t i = all.size(); i-- > 0;)
            if (all[i].type == type) return all[i];
        return {};
    }
    /* All that was sent so far is handled, on both sides. */
    void settle() {
        static std::uint32_t n = 0;
        const Id wm = c->object("xdg_wm_base");
        const int before = c->count("xdg_wm_base.pong");
        c->event(wm, wl::wm_base::ping, {++n});
        CHECK(until([&] { return c->count("xdg_wm_base.pong") > before; }));
        pump();
    }

    Id surface(WindowId w = 0) {    // (the client counts its objects as the compositor does)
        void *get = dlsym(dlopen("libwayland-client.so.0", RTLD_NOW), "wl_proxy_get_id");
        return reinterpret_cast<Id (*)(void *)>(get)(system->native(w).window);
    }
    void enter(Id on, double x, double y) {
        const Id mouse = c->object("wl_pointer");
        c->event(mouse, wl::pointer::enter, {c->serial(), on, x, y});
        c->event(mouse, wl::pointer::frame);
    }
    void button(std::uint32_t code, bool down) {
        c->event(c->object("wl_pointer"), wl::pointer::button, {c->serial(), 5u, code, down ? 1u : 0u});
        c->event(c->object("wl_pointer"), wl::pointer::frame);
    }
    void key(std::uint32_t code, bool down) {
        c->event(c->object("wl_keyboard"), wl::keyboard::key, {c->serial(), 7u, code, down ? 1u : 0u});
    }
    void mods(std::uint32_t held) {
        c->event(c->object("wl_keyboard"), wl::keyboard::modifiers, {c->serial(), held, 0u, 0u, 0u});
    }
    void focus() {
        c->event(c->object("wl_keyboard"), wl::keyboard::enter, {c->serial(), surface(), std::vector<std::uint32_t>{}});
        CHECK(comes(EventType::window_focus));
    }
    /* The surface of the frame that is there, by the place of its subsurface. */
    Id frame(int x, int y) {
        const std::lock_guard<std::mutex> l(c->lock);
        Id sub = 0;
        for (const Call &i : c->calls)
            if (i.what == "wl_subsurface.set_position" && i.with[0].i() == x && i.with[1].i() == y) sub = i.object;
        for (const Call &i : c->calls)
            if (i.what == "wl_subcompositor.get_subsurface" && i.with[0].u == sub) return i.with[1].u;
        return 0;
    }
};

}  // namespace

TEST(the_messages_are_those_of_libwayland) {
    void *library = dlopen("libwayland-client.so.0", RTLD_NOW);
    if (!library) return std::printf("  no libwayland here: not tested\n"), void();
    int known = 0;
    for (const wl::Interface *mine : wl::all_interfaces) {
        const auto *theirs = static_cast<const wl::Interface *>(dlsym(library, (std::string(mine->name) + "_interface").c_str()));
        if (!theirs) continue;
        ++known;
        CHECK(std::strcmp(mine->name, theirs->name) == 0);
        // (Either may be newer.)
        auto same = [&](const wl::Message *a, int n, const wl::Message *b, int m) {
            for (int i = 0; i < std::min(n, m); ++i)
                if (std::strcmp(a[i].name, b[i].name) != 0 || std::strcmp(a[i].signature, b[i].signature) != 0) {
                    std::printf("  %s.%s %s: %s %s\n", mine->name, a[i].name, a[i].signature, b[i].name, b[i].signature);
                    CHECK(false);
                }
        };
        same(mine->requests, mine->request_count, theirs->requests, theirs->request_count);
        same(mine->events, mine->event_count, theirs->events, theirs->event_count);
    }
    CHECK(known >= 15);
}

TEST(a_window_opens) {
    Fixture f;
    if (!f) return;
    CHECK(f.system->native(0).kind == NativeWindow::Kind::wayland);
    CHECK(f.system->native(0).display != nullptr);
    CHECK_EQ(f.system->window_size(0).x, 300);
    CHECK_EQ(f.system->window_size(0).y, 200);
    CHECK_EQ(f.system->framebuffer_size(0).width, 300);
    CHECK(f.system->window_shown(0));
    f.settle();
    CHECK(f.c->last("xdg_toplevel.set_title").with[0].s == "test");
    CHECK(!f.c->last("xdg_toplevel.set_app_id").with[0].s.empty());
    CHECK_EQ(f.c->count("xdg_surface.ack_configure"), 1);
    const PlatformCapabilities can = f.system->capabilities();
    CHECK(can.windows && !can.position_windows);
    CHECK(make_window_system() == nullptr);    // one at a time
    // A title that no message can carry whole is cut between two letters.
    std::string longest;
    for (int i = 0; i < 3000; ++i) longest += "\xE3\x81\x82";
    f.system->set_window_title(0, longest);
    f.settle();
    const std::string cut = f.c->last("xdg_toplevel.set_title").with[0].s;
    CHECK(cut.size() > 900 && cut.size() < 4000 && cut.size() % 3 == 0);
}

TEST(the_compositor_changes_a_window) {
    Fixture f(Kind().with("zxdg_decoration_manager_v1"));
    if (!f) return;
    const Id top = f.c->object("xdg_toplevel");
    f.c->configure(top, 640, 480, {3, 4});    // being resized, active
    CHECK(f.comes(EventType::window_resize));
    // (The title bar is in it, but not of the contents.)
    CHECK_EQ(f.last(EventType::window_resize).size.x, 640);
    CHECK_EQ(f.last(EventType::window_resize).size.y, 448);
    CHECK_EQ(f.system->framebuffer_size(0).height, 448);
    f.settle();
    CHECK_EQ(f.c->last("xdg_surface.set_window_geometry").with[1].i(), -32);
    CHECK_EQ(f.c->last("xdg_surface.set_window_geometry").with[3].i(), 480);
    f.c->configure(top, 1600, 1000, {1, 4});
    CHECK(f.until([&] { return f.system->window_size(0).x == 1600; }));
    f.c->configure(top, 0, 0, {4});    // back to what it was
    CHECK(f.until([&] { return f.system->window_size(0).x == 640 && f.system->window_size(0).y == 448; }));
    f.c->configure(top, 1600, 1000, {2, 4});    // all of the screen: no title bar
    CHECK(f.until([&] { return f.system->window_size(0).y == 1000; }));
    f.c->configure(top, 0, 0, {9});
    CHECK(f.comes(EventType::window_minimize));
    CHECK(!f.system->window_shown(0));
    f.all.clear();
    f.c->configure(top, 0, 0, {4});
    CHECK(f.comes(EventType::window_restore));
    CHECK(f.system->window_shown(0));
    f.system->set_window_rect(0, {50, 50, 200, 100});
    CHECK(f.comes(EventType::window_resize));
    CHECK_EQ(f.system->window_size(0).x, 200);
    f.c->event(top, wl::toplevel::close);
    CHECK(f.comes(EventType::window_close));
}

TEST(a_window_that_keeps_its_size) {
    Fixture f(Kind(), {.title = "test", .rect = {0, 0, 300, 200}, .resizable = false});
    if (!f) return;
    f.settle();
    CHECK_EQ(f.c->last("xdg_toplevel.set_min_size").with[0].i(), 300);
    CHECK_EQ(f.c->last("xdg_toplevel.set_max_size").with[1].i(), 232);
}

TEST(frames_are_drawn_where_the_compositor_does_not) {
    Fixture f;
    if (!f) return;
    f.settle();
    const Id title = f.frame(0, -32), left = f.frame(-8, -32), top = f.frame(-8, -40), right = f.frame(300, -32);
    CHECK(title && left && top && right && f.frame(-8, 200));
    // The title is really written in it.
    {
        const std::lock_guard<std::mutex> l(f.c->lock);
        int width = 0, letters = 0;
        for (const Call &c : f.c->calls) {
            if (c.what != "wl_shm.create_pool" || c.with[2].i() != 300 * 32 * 4) continue;
            void *memory = mmap(nullptr, 300 * 32 * 4, PROT_READ, MAP_PRIVATE, c.with[1].file, 0);
            CHECK(memory != MAP_FAILED);
            const auto *p = static_cast<const std::uint32_t *>(memory);
            width = 300;
            letters = 0;
            for (int y = 4; y < 28; ++y)
                for (int x = 8; x < 60; ++x) letters += p[y * width + x] != p[0];
            CHECK_EQ(p[0] >> 24, 255);
            munmap(memory, 300 * 32 * 4);
        }
        CHECK(width == 300);
        if (system_ui_fonts().empty()) std::printf("  no fonts here\n");
        else CHECK(letters > 20);
    }
    f.enter(title, 40, 10);
    f.button(0x110, true);
    CHECK(f.asks("xdg_toplevel.move"));
    // Again soon: the double click.
    f.button(0x110, false);
    f.button(0x110, true);
    CHECK(f.asks("xdg_toplevel.set_maximized"));
    f.button(0x111, true);
    CHECK(f.asks("xdg_toplevel.show_window_menu"));
    f.enter(title, 300 - 100, 10);
    f.button(0x110, true);
    f.button(0x110, false);
    CHECK(f.asks("xdg_toplevel.set_minimized"));
    f.enter(left, 4, 100);
    f.button(0x110, true);
    CHECK(f.asks("xdg_toplevel.resize"));
    CHECK_EQ(f.c->last("xdg_toplevel.resize").with[2].u, 4);
    f.enter(top, 2, 4);    // a corner
    f.button(0x110, true);
    CHECK(f.asks("xdg_toplevel.resize", 2));
    CHECK_EQ(f.c->last("xdg_toplevel.resize").with[2].u, 5);
    CHECK_EQ(f.count(EventType::window_close), 0);
    f.enter(title, 290, 10);
    f.button(0x110, true);
    f.button(0x110, false);
    CHECK(f.comes(EventType::window_close));
    CHECK_EQ(f.count(EventType::pointer_down), 0);    // nothing of that is the program's
    CHECK_EQ(f.count(EventType::pointer_enter), 0);
    // A finger on the button does too.
    f.all.clear();
    f.c->event(f.c->object("wl_touch"), wl::touch::down, {f.c->serial(), 1u, title, 0, 290.0, 10.0});
    CHECK(f.comes(EventType::window_close));
}

TEST(no_frame_where_none_is_wanted) {
    Kind kind;
    kind.draws_frames = true;
    {
        Fixture f(kind.with("zxdg_decoration_manager_v1"));
        if (!f) return;
        f.settle();
        CHECK_EQ(f.c->last("zxdg_toplevel_decoration_v1.set_mode").with[0].u, 2);
        CHECK_EQ(f.c->count("wl_subcompositor.get_subsurface"), 0);
        CHECK_EQ(f.c->last("xdg_surface.set_window_geometry").with[1].i(), 0);
    }
    Fixture f(Kind(), {.title = "test", .rect = {0, 0, 300, 200}, .decorated = false});
    f.settle();
    CHECK_EQ(f.c->count("wl_subcompositor.get_subsurface"), 0);
}

TEST(a_scale_of_whole_numbers) {
    Fixture f;
    if (!f) return;
    f.c->event(f.surface(), wl::surface::preferred_buffer_scale, {2});
    CHECK(f.comes(EventType::window_scale));
    CHECK_EQ(f.system->window_scale(0), 2);
    CHECK_EQ(f.system->window_size(0).x, 300);
    CHECK_EQ(f.system->framebuffer_size(0).width, 600);
    f.settle();
    CHECK_EQ(f.c->last("wl_surface.set_buffer_scale").with[0].i(), 2);
}

TEST(a_scale_by_the_screen) {
    Kind kind;
    kind.output_scale = 3;
    Fixture f(kind.with("wl_compositor", 4));
    if (!f) return;
    CHECK_EQ(f.system->window_scale(0), 3);    // there is only one it can be on
    f.c->event(f.surface(), wl::surface::enter, {f.c->object("wl_output")});
    f.c->event(f.c->object("wl_output"), wl::output::scale, {1});
    CHECK(f.comes(EventType::window_scale));
    CHECK_EQ(f.system->framebuffer_size(0).width, 300);
}

TEST(a_scale_with_a_fraction) {
    Fixture f(Kind().with("wp_viewporter").with("wp_fractional_scale_manager_v1"));
    if (!f) return;
    f.c->event(f.c->object("wp_fractional_scale_v1"), wl::fractional_scale::preferred_scale, {150u});
    CHECK(f.comes(EventType::window_scale));
    CHECK_NEAR(f.system->window_scale(0), 1.25, 1e-6);
    CHECK_EQ(f.system->framebuffer_size(0).width, 375);
    CHECK_EQ(f.system->framebuffer_size(0).height, 250);
    f.settle();
    CHECK_EQ(f.c->count("wl_surface.set_buffer_scale"), 0);
    CHECK(f.c->count("wp_viewport.set_destination") > 0);
}

TEST(the_mouse) {
    Fixture f;
    if (!f) return;
    const Id mouse = f.c->object("wl_pointer");
    f.enter(f.surface(), 10.5, 20);
    CHECK(f.comes(EventType::pointer_move));
    CHECK_EQ(f.count(EventType::pointer_enter), 1);
    CHECK_NEAR(f.last(EventType::pointer_move).pos.x, 10.5, 1e-6);
    for (auto [code, wanted] : {std::pair{0x110u, PointerButton::left}, {0x111u, PointerButton::right}, {0x112u, PointerButton::middle},
                                {0x113u, PointerButton::x1}, {0x114u, PointerButton::x2}}) {
        f.all.clear();
        f.button(code, true);
        f.button(code, false);
        CHECK(f.comes(EventType::pointer_up));
        CHECK(f.last(EventType::pointer_down).button == wanted);
        CHECK(f.last(EventType::pointer_up).button == wanted);
        CHECK_NEAR(f.last(EventType::pointer_down).pos.y, 20, 1e-6);
    }
    f.c->event(mouse, wl::pointer::motion, {9u, 50.0, 60.0});
    f.settle();
    CHECK_EQ(f.last(EventType::pointer_move).pos.x, 50);
    // It goes with a button held.
    f.all.clear();
    f.button(0x110, true);
    f.c->event(mouse, wl::pointer::leave, {f.c->serial(), f.surface()});
    CHECK(f.comes(EventType::pointer_leave));
    CHECK_EQ(f.count(EventType::pointer_cancel), 1);
}

TEST(the_wheel) {
    Fixture f;
    if (!f) return;
    const Id mouse = f.c->object("wl_pointer");
    f.enter(f.surface(), 10, 20);
    // A notch down: one event, though it is told twice.
    f.c->event(mouse, wl::pointer::axis_value120, {0u, 120});
    f.c->event(mouse, wl::pointer::axis, {3u, 0u, 15.0});
    f.c->event(mouse, wl::pointer::frame);
    f.settle();
    CHECK_EQ(f.count(EventType::wheel), 1);
    CHECK_EQ(f.last(EventType::wheel).delta.y, -1);
    CHECK(!f.last(EventType::wheel).precise);
    f.all.clear();
    f.c->event(mouse, wl::pointer::axis_value120, {0u, -30});
    f.c->event(mouse, wl::pointer::frame);
    f.settle();
    CHECK_NEAR(f.last(EventType::wheel).delta.y, 0.25, 1e-6);
    CHECK(f.last(EventType::wheel).precise);
    // Two fingers.
    f.all.clear();
    f.c->event(mouse, wl::pointer::axis, {3u, 1u, 5.0});
    f.c->event(mouse, wl::pointer::axis, {3u, 0u, -20.0});
    f.c->event(mouse, wl::pointer::frame);
    f.settle();
    CHECK_EQ(f.count(EventType::wheel), 1);
    CHECK_NEAR(f.last(EventType::wheel).delta.x, 0.5, 1e-6);
    CHECK_NEAR(f.last(EventType::wheel).delta.y, 2, 1e-6);
    CHECK(f.last(EventType::wheel).precise);
}

TEST(the_cursor) {
    {
        Fixture f(Kind().with("wp_cursor_shape_manager_v1"));
        if (!f) return;
        f.enter(f.surface(), 10, 20);
        CHECK(f.asks("wp_cursor_shape_device_v1.set_shape"));
        CHECK_EQ(f.c->last("wp_cursor_shape_device_v1.set_shape").with[1].u, 1);
        f.system->set_cursor(0, Cursor::text);
        CHECK(f.asks("wp_cursor_shape_device_v1.set_shape", 2));
        CHECK_EQ(f.c->last("wp_cursor_shape_device_v1.set_shape").with[1].u, 9);
        f.system->set_cursor(0, Cursor::hidden);
        CHECK(f.asks("wl_pointer.set_cursor"));
        CHECK_EQ(f.c->last("wl_pointer.set_cursor").with[1].u, 0);
        // Over the frame it is the frame's.
        f.enter(f.frame(-8, -32), 4, 100);
        CHECK(f.asks("wp_cursor_shape_device_v1.set_shape", 3));
        CHECK_EQ(f.c->last("wp_cursor_shape_device_v1.set_shape").with[1].u, 26);
    }
    Fixture f;    // by a picture
    f.enter(f.surface(), 10, 20);
    if (!dlopen("libwayland-cursor.so.0", RTLD_NOW)) return std::printf("  no libwayland-cursor here\n"), void();
    CHECK(f.asks("wl_pointer.set_cursor"));
    CHECK(f.c->last("wl_pointer.set_cursor").with[1].u != 0);
}

TEST(keys_and_text) {
    Fixture f;
    if (!f) return;
    if (!dlopen("libxkbcommon.so.0", RTLD_NOW)) return std::printf("  no libxkbcommon here: not tested\n"), void();
    f.focus();
    f.key(30, true);    // no text is wanted yet
    f.key(30, false);
    CHECK(f.comes(EventType::key_up));
    CHECK(f.last(EventType::key_down).key == Key::a);
    CHECK_EQ(f.last(EventType::key_down).codepoint, 'a');
    CHECK_EQ(f.count(EventType::text), 0);
    f.system->start_text_input(0, TextInputKind::text, {});
    f.key(30, true);
    f.key(30, false);
    CHECK(f.comes(EventType::text));
    CHECK(f.last(EventType::text).text == "a");
    f.key(42, true);
    f.mods(1);
    f.key(48, true);
    f.key(48, false);
    CHECK(f.until([&] { return f.last(EventType::text).text == "B"; }));
    CHECK(f.last(EventType::key_down).key == Key::b);
    CHECK_EQ(f.last(EventType::key_down).codepoint, 'b');
    CHECK(f.last(EventType::key_down).mods & mod_shift);
    f.key(42, false);
    f.mods(4);
    f.all.clear();
    f.key(30, true);    // Ctrl+A is not text
    f.key(30, false);
    f.key(28, true);    // nor is Enter
    f.key(28, false);
    f.settle();
    CHECK_EQ(f.count(EventType::text), 0);
    CHECK((f.last(EventType::key_down).mods & (mod_ctrl | mod_primary)) == (mod_ctrl | mod_primary));
    CHECK(f.last(EventType::key_down).key == Key::enter);
    // An accent, and its letter.
    f.mods(0);
    f.key(40, true);
    f.key(40, false);
    f.key(18, true);
    f.key(18, false);
    f.settle();
    CHECK(f.last(EventType::text).text == "\xC3\xA9");
    CHECK_EQ(f.count(EventType::text), 1);
}

TEST(a_held_key_repeats) {
    Fixture f;
    if (!f) return;
    if (!dlopen("libxkbcommon.so.0", RTLD_NOW)) return std::printf("  no libxkbcommon here: not tested\n"), void();
    f.focus();
    f.system->start_text_input(0, TextInputKind::text, {});
    f.key(30, true);
    CHECK(f.until([&] { return f.count(EventType::text) >= 4; }));
    CHECK(f.last(EventType::key_down).repeat);
    CHECK(std::find_if(f.all.begin(), f.all.end(), [](const Event &e) { return e.type == EventType::key_down; })->repeat == false);
    f.key(30, false);
    CHECK(f.comes(EventType::key_up));
    f.all.clear();
    f.until([] { return false; }, 0.2);
    CHECK_EQ(f.count(EventType::key_down), 0);
    f.key(42, true);    // Shift does not
    f.until([] { return false; }, 0.2);
    CHECK_EQ(f.count(EventType::key_down), 1);
    f.key(30, true);
    f.c->event(f.c->object("wl_keyboard"), wl::keyboard::leave, {f.c->serial(), f.surface()});
    CHECK(f.comes(EventType::window_blur));
    f.all.clear();
    f.until([] { return false; }, 0.2);
    CHECK_EQ(f.count(EventType::key_down), 0);
}

TEST(fingers) {
    Fixture f;
    if (!f) return;
    const Id touch = f.c->object("wl_touch");
    f.c->event(touch, wl::touch::down, {f.c->serial(), 1u, f.surface(), 0, 10.0, 20.0});
    f.c->event(touch, wl::touch::down, {f.c->serial(), 1u, f.surface(), 1, 30.0, 40.0});
    f.c->event(touch, wl::touch::motion, {2u, 1, 35.0, 45.0});
    f.c->event(touch, wl::touch::up, {f.c->serial(), 3u, 0});
    CHECK(f.comes(EventType::pointer_up));
    CHECK_EQ(f.count(EventType::pointer_down), 2);
    CHECK(f.last(EventType::pointer_down).kind == PointerKind::touch);
    CHECK(f.last(EventType::pointer_down).button == PointerButton::left);
    CHECK_EQ(f.last(EventType::pointer_move).pos.x, 35);
    CHECK(f.last(EventType::pointer_move).pointer == f.last(EventType::pointer_down).pointer);
    CHECK(f.last(EventType::pointer_up).pointer != f.last(EventType::pointer_down).pointer);
    CHECK(f.last(EventType::pointer_up).pointer != 0);
    f.c->event(touch, wl::touch::cancel);
    CHECK(f.comes(EventType::pointer_cancel));
    CHECK_EQ(f.count(EventType::pointer_cancel), 1);
}

TEST(a_pen) {
    Fixture f(Kind().with("zwp_tablet_manager_v2"));
    if (!f) return;
    const Id seat = f.c->object("zwp_tablet_seat_v2");
    const Id tablet = f.c->offer(wl::tablet::interface, 1);
    f.c->event(seat, wl::tablet_seat::tablet_added, {tablet});
    const Id pen = f.c->offer(wl::tablet_tool::interface, 1);
    f.c->event(seat, wl::tablet_seat::tool_added, {pen});
    f.c->event(pen, wl::tablet_tool::done);
    f.c->event(pen, wl::tablet_tool::proximity_in, {f.c->serial(), tablet, f.surface()});
    f.c->event(pen, wl::tablet_tool::motion, {10.0, 20.0});
    f.c->event(pen, wl::tablet_tool::frame, {1u});
    CHECK(f.comes(EventType::pointer_move));
    CHECK(f.last(EventType::pointer_move).kind == PointerKind::pen);
    f.c->event(pen, wl::tablet_tool::down, {f.c->serial()});
    f.c->event(pen, wl::tablet_tool::pressure, {32768u});
    f.c->event(pen, wl::tablet_tool::frame, {2u});
    CHECK(f.comes(EventType::pointer_down));
    CHECK_NEAR(f.last(EventType::pointer_down).pressure, 0.5, 0.01);
    CHECK_EQ(f.last(EventType::pointer_down).pos.y, 20);
    f.c->event(pen, wl::tablet_tool::up);
    f.c->event(pen, wl::tablet_tool::proximity_out);
    f.c->event(pen, wl::tablet_tool::frame, {3u});
    CHECK(f.comes(EventType::pointer_leave));
    CHECK_EQ(f.count(EventType::pointer_up), 1);
    CHECK_EQ(f.count(EventType::pointer_cancel), 0);
    f.c->event(pen, wl::tablet_tool::removed);
    f.c->event(tablet, wl::tablet::removed);
    CHECK(f.asks("zwp_tablet_tool_v2.destroy"));
    CHECK(f.asks("zwp_tablet_v2.destroy"));
}

TEST(an_input_method) {
    Fixture f(Kind().with("zwp_text_input_manager_v3"));
    if (!f) return;
    const Id text = f.c->object("zwp_text_input_v3");
    f.c->event(text, wl::text_input::enter, {f.surface()});
    f.settle();
    CHECK_EQ(f.c->count("zwp_text_input_v3.enable"), 0);    // no field yet
    f.system->start_text_input(0, TextInputKind::email, {10, 20, 1, 16});
    CHECK(f.asks("zwp_text_input_v3.commit"));
    CHECK_EQ(f.c->count("zwp_text_input_v3.enable"), 1);
    CHECK_EQ(f.c->last("zwp_text_input_v3.set_content_type").with[1].u, 6);
    CHECK_EQ(f.c->last("zwp_text_input_v3.set_cursor_rectangle").with[1].i(), 20);
    // Two letters of three bytes each, the second of them being converted.
    f.c->event(text, wl::text_input::preedit_string, {"\xE3\x81\x8B\xE3\x81\xAA", 3, 6});
    f.c->event(text, wl::text_input::done, {1u});
    CHECK(f.comes(EventType::composition));
    CHECK(f.last(EventType::composition).text == "\xE3\x81\x8B\xE3\x81\xAA");
    CHECK_EQ(f.last(EventType::composition).cursor, 1);
    CHECK_EQ(f.last(EventType::composition).selection_length, 1);
    // The caret moves with it.
    f.system->start_text_input(0, TextInputKind::email, {30, 20, 1, 16});
    CHECK(f.asks("zwp_text_input_v3.commit", 2));
    CHECK_EQ(f.c->count("zwp_text_input_v3.enable"), 1);
    // The first is done with, the next one begun.
    f.all.clear();
    f.c->event(text, wl::text_input::commit_string, {"\xE4\xBB\xAE"});
    f.c->event(text, wl::text_input::preedit_string, {"n", 1, 1});
    f.c->event(text, wl::text_input::done, {2u});
    f.settle();
    CHECK_EQ(static_cast<int>(f.all.size()), 3);
    if (f.all.size() == 3) {
        CHECK(f.all[0].type == EventType::composition && f.all[0].text.empty());
        CHECK(f.all[1].type == EventType::text && f.all[1].text == "\xE4\xBB\xAE");
        CHECK(f.all[2].type == EventType::composition && f.all[2].text == "n" && f.all[2].cursor == 1);
    }
    f.system->stop_text_input(0);
    CHECK(f.asks("zwp_text_input_v3.disable"));
    f.system->start_text_input(0, TextInputKind::password, {});
    f.settle();
    CHECK_EQ(f.c->count("zwp_text_input_v3.enable"), 1);
}

namespace {

/* Another program puts something on the clipboard. */
Id put(Fixture &f, std::map<std::string, std::string> what) {
    const Id device = f.c->object("wl_data_device"), offer = f.c->offer(wl::data_offer::interface, 3);
    f.c->event(device, wl::data_device::data_offer, {offer});
    for (const auto &[kind, data] : what) f.c->event(offer, wl::data_offer::offer, {kind.c_str()});
    const std::lock_guard<std::mutex> l(f.c->lock);
    f.c->offered = std::move(what);
    return offer;
}
/* And one takes what is there from us. */
std::string fetch(Fixture &f, const char *kind) {
    int ends[2];
    CHECK(pipe2(ends, O_CLOEXEC) == 0);
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    f.c->event(f.c->last("wl_data_device.set_selection").with[0].u, wl::data_source::send, {kind, Value::of_file(ends[1])});
    close(ends[1]);
    std::string got;
    CHECK(f.until([&] {
        char some[4096];
        for (;;) {
            const ssize_t n = read(ends[0], some, sizeof some);
            if (n <= 0) return n == 0;
            got.append(some, static_cast<std::size_t>(n));
        }
    }));
    close(ends[0]);
    return got;
}

}  // namespace

TEST(text_from_the_clipboard_and_to_it) {
    Fixture f;
    if (!f) return;
    f.system->request_clipboard_text(0);    // nothing there
    CHECK(f.comes(EventType::clipboard_text));
    CHECK(f.last(EventType::clipboard_text).text.empty());
    const std::string large(300000, 'x');
    for (const std::string &text : {std::string("one\r\ntwo"), std::string("\xE3\x81\x82")}) {
        f.all.clear();
        const Id offer = put(f, {{"text/plain;charset=utf-8", text}, {"image/png", "no"}});
        f.c->event(f.c->object("wl_data_device"), wl::data_device::selection, {offer});
        f.settle();
        f.system->request_clipboard_text(0);
        CHECK(f.comes(EventType::clipboard_text));
        CHECK(f.last(EventType::clipboard_text).text == (text[0] == 'o' ? "one\ntwo" : text));
    }
    f.enter(f.surface(), 1, 1);
    f.button(0x110, true);
    f.settle();
    f.system->set_clipboard_text(large);
    CHECK(f.asks("wl_data_device.set_selection"));
    CHECK(f.c->last("wl_data_device.set_selection").with[1].u != 0);
    CHECK(fetch(f, "UTF8_STRING") == large);
    CHECK(fetch(f, "image/png").empty());
    // One that asks and does not wait must not end us.
    int ends[2];
    CHECK(pipe2(ends, O_CLOEXEC) == 0);
    f.c->event(f.c->last("wl_data_device.set_selection").with[0].u, wl::data_source::send, {"text/plain", Value::of_file(ends[1])});
    close(ends[0]);
    close(ends[1]);
    f.settle();
    f.all.clear();
    f.system->request_clipboard_text(0);
    CHECK(f.comes(EventType::clipboard_text));
    CHECK(f.last(EventType::clipboard_text).text == large);
    // Another program takes it over.
    f.c->event(f.c->last("wl_data_device.set_selection").with[0].u, wl::data_source::cancelled);
    f.settle();
    f.all.clear();
    f.system->request_clipboard_text(0);
    CHECK(f.comes(EventType::clipboard_text));
    CHECK(f.last(EventType::clipboard_text).text != large);
}

TEST(pictures_on_the_clipboard) {
    Fixture f;
    if (!f) return;
    std::string png("\x89PNG\r\n\x1A\n\0\r\0", 12);
    const Id offer = put(f, {{"image/png", png}});
    f.c->event(f.c->object("wl_data_device"), wl::data_device::selection, {offer});
    f.settle();
    CHECK(f.system->request_clipboard_image(0));
    CHECK(f.comes(EventType::clipboard_image));
    CHECK(f.last(EventType::clipboard_image).text == png);
    ClipboardImage image;
    png += "ours";
    image.png = png;
    CHECK(f.system->set_clipboard_image(image));
    CHECK(f.asks("wl_data_device.set_selection"));
    CHECK(fetch(f, "image/png") == png);
    f.all.clear();
    CHECK(f.system->request_clipboard_image(0));
    CHECK(f.comes(EventType::clipboard_image));
    CHECK(f.last(EventType::clipboard_image).text == png);
}

TEST(files_are_dropped) {
    Fixture f;
    if (!f) return;
    const Id device = f.c->object("wl_data_device");
    Id offer = put(f, {{"text/uri-list", "file:///tmp/a%20b.txt\r\nfile:///tmp/c\r\n"}});
    f.c->event(device, wl::data_device::enter, {f.c->serial(), f.surface(), 10.0, 20.0, offer});
    CHECK(f.comes(EventType::files_over));
    CHECK(f.asks("wl_data_offer.set_actions"));
    CHECK(f.c->last("wl_data_offer.accept").with[1].s == "text/uri-list");
    f.c->event(offer, wl::data_offer::action, {1u});
    f.c->event(device, wl::data_device::motion, {1u, 15.0, 25.0});
    f.c->event(device, wl::data_device::drop);
    f.c->event(device, wl::data_device::leave);
    CHECK(f.comes(EventType::files_drop));
    CHECK(f.last(EventType::files_drop).text == "/tmp/a b.txt\n/tmp/c");
    CHECK_EQ(f.last(EventType::files_drop).pos.x, 15);
    CHECK_EQ(f.count(EventType::files_leave), 0);
    CHECK(f.asks("wl_data_offer.finish"));
    // It only passes.
    f.all.clear();
    offer = put(f, {{"text/uri-list", "file:///tmp/c\r\n"}});
    f.c->event(device, wl::data_device::enter, {f.c->serial(), f.surface(), 10.0, 20.0, offer});
    f.c->event(device, wl::data_device::leave);
    CHECK(f.comes(EventType::files_leave));
    // Something else is not wanted.
    f.all.clear();
    offer = put(f, {{"text/plain", "x"}});
    f.c->event(device, wl::data_device::enter, {f.c->serial(), f.surface(), 10.0, 20.0, offer});
    f.c->event(device, wl::data_device::drop);
    f.settle();
    CHECK_EQ(f.count(EventType::files_over) + f.count(EventType::files_drop), 0);
}

TEST(popups_go_by_their_parent) {
    Fixture f;
    if (!f) return;
    const WindowId menu = f.system->create_window({.rect = {20, 190, 120, 80}, .popup = true});
    CHECK(menu != 0);
    // In the parent's frame, whose title bar is 32 high.
    CHECK_EQ(f.c->last("xdg_positioner.set_anchor_rect").with[0].i() + f.c->last("xdg_positioner.set_offset").with[0].i(), 20);
    CHECK_EQ(f.c->last("xdg_positioner.set_anchor_rect").with[1].i() + f.c->last("xdg_positioner.set_offset").with[1].i(), 222);
    CHECK_EQ(f.system->window_size(menu).x, 120);
    CHECK(f.system->window_shown(menu));
    CHECK_EQ(f.c->count("xdg_popup.grab"), 0);    // the parent keeps the keyboard
    basic::Vec2 at{5, 5};
    CHECK(f.system->map_point(menu, 0, at));
    CHECK_EQ(at.x, 25);
    CHECK_EQ(at.y, 195);
    // The compositor may move one, here at the right side of the screen. One of a popup.
    {
        const std::lock_guard<std::mutex> l(f.c->lock);
        f.c->slide = 30;
    }
    const WindowId more = f.system->create_window({.rect = {120, 0, 60, 40}, .parent = menu, .popup = true});
    CHECK(more != 0);
    at = {0, 0};
    CHECK(f.system->map_point(more, menu, at));
    CHECK_EQ(at.x, 90);
    CHECK_EQ(at.y, 0);
    f.all.clear();
    f.system->set_window_rect(menu, {0, 0, 100, 50});
    CHECK(f.asks("xdg_popup.reposition"));
    CHECK(f.comes(EventType::window_resize, menu));
    CHECK_EQ(f.system->window_size(menu).y, 50);
    // The mouse on it.
    f.enter(f.surface(more), 3, 4);
    CHECK(f.comes(EventType::pointer_enter, more));
    f.c->event(f.c->object("xdg_popup"), wl::popup::popup_done);
    CHECK(f.until([&] { return f.count(EventType::window_close, menu) + f.count(EventType::window_close, more) == 1; }));
    // The inner one has to go first; that is seen to.
    f.system->destroy_window(menu);
    f.settle();
    CHECK_EQ(f.c->count("xdg_popup.destroy"), 2);
    CHECK(!f.system->map_point(menu, 0, at));
    // Its area is as large as the screen can be around the window.
    const basic::Rect area = f.system->work_area(0);
    CHECK_EQ(area.x, 300 - 1600);
    CHECK_EQ(area.x + area.w, 1600);
}

TEST(a_second_window) {
    Fixture f(Kind().with("xdg_activation_v1"));
    if (!f) return;
    const WindowId tool = f.system->create_window({.title = "tools", .rect = {0, 0, 100, 80}, .tool = true});
    CHECK(tool != 0);
    CHECK(f.asks("xdg_toplevel.set_parent"));
    basic::Vec2 at{};
    CHECK(!f.system->map_point(tool, 0, at));    // nobody knows
    f.system->focus_window(tool);
    CHECK(f.asks("xdg_activation_token_v1.commit"));
    f.c->event(f.c->object("xdg_activation_token_v1"), wl::activation_token::done, {"the token"});
    CHECK(f.asks("xdg_activation_v1.activate"));
    CHECK(f.c->last("xdg_activation_v1.activate").with[0].s == "the token");
    CHECK_EQ(f.c->last("xdg_activation_v1.activate").with[1].u, f.surface(tool));
    f.enter(f.surface(tool), 1, 1);
    CHECK(f.comes(EventType::pointer_enter, tool));
    f.system->destroy_window(tool);
    f.button(0x110, true);    // it was on its way
    f.settle();
    CHECK_EQ(f.c->count("xdg_toplevel.destroy"), 1);
}

TEST(a_compositor_with_the_least) {
    Kind kind;
    kind.globals = {{"wl_compositor", 1}, {"xdg_wm_base", 1}};
    Fixture f(kind);
    if (!f) return;
    CHECK(f.system->window_shown(0));
    const WindowId menu = f.system->create_window({.rect = {20, 20, 50, 50}, .popup = true});
    CHECK(menu != 0);
    f.system->set_window_rect(menu, {10, 10, 60, 50});
    f.system->set_cursor(0, Cursor::text);
    f.system->start_text_input(0, TextInputKind::text, {});
    f.system->focus_window(0);
    f.system->set_clipboard_text("here");
    f.system->request_clipboard_text(0);
    CHECK(f.comes(EventType::clipboard_text));
    CHECK(f.last(EventType::clipboard_text).text == "here");
    f.settle();
}

TEST(devices_come_and_go) {
    Kind kind;
    kind.devices = 0;
    Fixture f(kind);
    if (!f) return;
    CHECK_EQ(f.c->object("wl_pointer"), 0);
    const Id seat = f.c->object("wl_seat");
    f.c->event(seat, wl::seat::capabilities, {7u});
    f.settle();
    CHECK(f.c->object("wl_pointer") && f.c->object("wl_keyboard") && f.c->object("wl_touch"));
    f.enter(f.surface(), 1, 1);
    f.focus();
    f.c->event(seat, wl::seat::capabilities, {0u});
    CHECK(f.comes(EventType::window_blur));
    CHECK(f.comes(EventType::pointer_leave));
    f.settle();
    CHECK_EQ(f.c->object("wl_pointer"), 0);
}

TEST(waiting_ends) {
    Fixture f;
    if (!f) return;
    f.settle();
    double from = f.system->now();
    f.system->wait(0.05);
    CHECK(f.system->now() - from >= 0.04);
    std::thread other([&] { f.system->wake(); });
    from = f.system->now();
    f.system->wait(5.0);
    CHECK(f.system->now() - from < 3.0);
    other.join();
}

TEST(a_renderers_pace) {
    Fixture f;
    if (!f) return;
    wl::Pace pace;
    CHECK(pace.start(f.system->native(0).display));
    void *surface = f.system->native(0).window;
    pace.frame(surface);
    f.settle();
    CHECK_EQ(f.c->count("wl_surface.frame"), 1);
    // Hidden: it does not wait for ever, and asks no second time.
    double from = f.system->now();
    pace.frame(surface);
    CHECK(f.system->now() - from >= 0.08 && f.system->now() - from < 2.0);
    f.settle();
    CHECK_EQ(f.c->count("wl_surface.frame"), 1);
    f.c->event(f.c->last("wl_surface.frame").with[0].u, wl::callback::done, {1u});
    pace.frame(surface);
    f.settle();
    CHECK_EQ(f.c->count("wl_surface.frame"), 2);
    pace.forget(surface);
}

TEST(the_compositor_goes_away) {
    Fixture f;
    if (!f) return;
    const WindowId menu = f.system->create_window({.rect = {20, 20, 50, 50}, .popup = true});
    f.c->go_away();
    CHECK(f.comes(EventType::window_close));
    CHECK(!f.system->window_shown(0));
    CHECK_EQ(f.system->framebuffer_size(0).width, 0);
    CHECK_EQ(f.system->create_window({.title = "x"}), 0);
    f.system->set_window_title(0, "still here");
    f.system->set_cursor(0, Cursor::text);
    f.system->set_clipboard_text("x");
    f.system->set_window_rect(0, {0, 0, 10, 10});
    f.system->destroy_window(menu);
    // Told once, and it does not spin.
    f.all.clear();
    const double from = f.system->now();
    f.system->wait(0.05);
    CHECK(f.system->now() - from >= 0.04);
    f.pump();
    CHECK_EQ(f.count(EventType::window_close), 0);
}
