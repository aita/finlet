/*
 * What Finlet uses of Wayland: the messages of its protocols, and the libraries' functions, which
 * are loaded when a program runs. So a build needs no headers of Wayland, and a program starts on a
 * system without it.
 *
 * libwayland-client is needed. libxkbcommon (what keys mean) and libwayland-cursor (the theme's
 * cursors, where the compositor draws none by name) are used where they are.
 */
#ifndef FINLET_WINDOW_WAYLAND_HPP
#define FINLET_WINDOW_WAYLAND_HPP

#include <dlfcn.h>
#include <poll.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <initializer_list>
#include <memory>

#include "finlet/memory.hpp"

namespace finlet::wayland {

struct Display;
struct Queue;
struct Proxy;    // an object of the protocol, on our side

// ---- messages ----

struct Interface;
struct Message {
    const char *name, *signature;
    const Interface *const *types;    // of each argument that makes an object
};
struct Interface {
    const char *name;
    int version;
    int request_count;
    const Message *requests;
    int event_count;
    const Message *events;
};
struct Array {
    std::size_t size, allocated;
    void *data;
};

struct Fixed {    // 24.8 bits
    std::int32_t bits;
};
struct Fd {
    int fd;
};
union Argument {
    std::int32_t i;    // also a file (h) and a Fixed (f)
    std::uint32_t u;
    const char *s;
    Proxy *o;
    Array *a;

    Argument() noexcept : o(nullptr) {}    // an object that the request makes
    Argument(std::int32_t v) noexcept : i(v) {}
    Argument(std::uint32_t v) noexcept : u(v) {}
    Argument(const char *v) noexcept : s(v) {}
    Argument(Proxy *v) noexcept : o(v) {}
    Argument(Fixed v) noexcept : i(v.bits) {}
    Argument(Fd v) noexcept : i(v.fd) {}
    float fixed() const noexcept { return static_cast<float>(i) / 256.0f; }
};

/* The interface of the object that an event brings is the only type libwayland has to know. */
template <const Interface *I = nullptr>
inline constexpr const Interface *types[8] = {I};

/* Each interface is a namespace: its requests and events, numbered and described in order. The
   signature's letters: i, u: integers; f: fixed; s: text; o: an object; n: a new one; a: an array;
   h: a file; ? before one that may be null. */
#define FINLET_WL_NUMBER(name, ...) name,
#define FINLET_WL_REQUEST(name, signature) {#name, signature, types<>},
#define FINLET_WL_EVENT(name, signature, ...) {#name, signature, types<__VA_OPT__(&__VA_ARGS__::interface)>},
#define FINLET_WL_INTERFACE(space, name, version, REQUESTS, EVENTS)                                                   \
    namespace space {                                                                                                 \
    enum Request : std::uint32_t { REQUESTS(FINLET_WL_NUMBER) request_count };                                        \
    enum Event : std::uint32_t { EVENTS(FINLET_WL_NUMBER) event_count };                                              \
    inline constexpr Message requests[] = {REQUESTS(FINLET_WL_REQUEST){nullptr, nullptr, nullptr}};                   \
    inline constexpr Message events[] = {EVENTS(FINLET_WL_EVENT){nullptr, nullptr, nullptr}};                         \
    inline constexpr Interface interface{name, version, request_count, requests, event_count, events};                \
    }
#define FINLET_WL_NONE(X)

// ---- the core ----

#define R(X) X(bind, "usun")
#define E(X) X(global, "usu") X(global_remove, "u")
FINLET_WL_INTERFACE(registry, "wl_registry", 1, R, E)
#undef R
#undef E
#define E(X) X(done, "u")
FINLET_WL_INTERFACE(callback, "wl_callback", 1, FINLET_WL_NONE, E)
#undef E
#define R(X) X(create_surface, "n") X(create_region, "n")
FINLET_WL_INTERFACE(compositor, "wl_compositor", 6, R, FINLET_WL_NONE)
#undef R
#define R(X)                                                                                                          \
    X(destroy, "") X(attach, "?oii") X(damage, "iiii") X(frame, "n") X(set_opaque_region, "?o")                       \
    X(set_input_region, "?o") X(commit, "") X(set_buffer_transform, "2i") X(set_buffer_scale, "3i")                   \
    X(damage_buffer, "4iiii") X(offset, "5ii")
#define E(X) X(enter, "o") X(leave, "o") X(preferred_buffer_scale, "6i") X(preferred_buffer_transform, "6u")
FINLET_WL_INTERFACE(surface, "wl_surface", 6, R, E)
#undef R
#undef E
#define R(X) X(destroy, "") X(get_subsurface, "noo")
FINLET_WL_INTERFACE(subcompositor, "wl_subcompositor", 1, R, FINLET_WL_NONE)
#undef R
#define R(X)                                                                                                          \
    X(destroy, "") X(set_position, "ii") X(place_above, "o") X(place_below, "o") X(set_sync, "") X(set_desync, "")
FINLET_WL_INTERFACE(subsurface, "wl_subsurface", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(create_pool, "nhi")
#define E(X) X(format, "u")
FINLET_WL_INTERFACE(shm, "wl_shm", 1, R, E)
#undef R
#undef E
#define R(X) X(create_buffer, "niiiiu") X(destroy, "") X(resize, "i")
FINLET_WL_INTERFACE(shm_pool, "wl_shm_pool", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(destroy, "")
#define E(X) X(release, "")
FINLET_WL_INTERFACE(buffer, "wl_buffer", 1, R, E)
#undef R
#undef E
#define R(X) X(release, "3")
#define E(X)                                                                                                          \
    X(geometry, "iiiiissi") X(mode, "uiii") X(done, "2") X(scale, "2i") X(name, "4s") X(description, "4s")
FINLET_WL_INTERFACE(output, "wl_output", 4, R, E)
#undef R
#undef E

#define R(X) X(get_pointer, "n") X(get_keyboard, "n") X(get_touch, "n") X(release, "5")
#define E(X) X(capabilities, "u") X(name, "2s")
FINLET_WL_INTERFACE(seat, "wl_seat", 9, R, E)
#undef R
#undef E
#define R(X) X(set_cursor, "u?oii") X(release, "3")
#define E(X)                                                                                                          \
    X(enter, "uoff") X(leave, "uo") X(motion, "uff") X(button, "uuuu") X(axis, "uuf") X(frame, "5")                   \
    X(axis_source, "5u") X(axis_stop, "5uu") X(axis_discrete, "5ui") X(axis_value120, "8ui")                          \
    X(axis_relative_direction, "9uu")
FINLET_WL_INTERFACE(pointer, "wl_pointer", 9, R, E)
#undef R
#undef E
#define R(X) X(release, "3")
#define E(X)                                                                                                          \
    X(keymap, "uhu") X(enter, "uoa") X(leave, "uo") X(key, "uuuu") X(modifiers, "uuuuu") X(repeat_info, "4ii")
FINLET_WL_INTERFACE(keyboard, "wl_keyboard", 9, R, E)
#undef E
#define E(X)                                                                                                          \
    X(down, "uuoiff") X(up, "uui") X(motion, "uiff") X(frame, "") X(cancel, "") X(shape, "6iff")                      \
    X(orientation, "6if")
FINLET_WL_INTERFACE(touch, "wl_touch", 9, R, E)
#undef R
#undef E

#define R(X) X(accept, "u?s") X(receive, "sh") X(destroy, "") X(finish, "3") X(set_actions, "3uu")
#define E(X) X(offer, "s") X(source_actions, "3u") X(action, "3u")
FINLET_WL_INTERFACE(data_offer, "wl_data_offer", 3, R, E)
#undef R
#undef E
#define R(X) X(offer, "s") X(destroy, "") X(set_actions, "3u")
#define E(X)                                                                                                          \
    X(target, "?s") X(send, "sh") X(cancelled, "") X(dnd_drop_performed, "3") X(dnd_finished, "3") X(action, "3u")
FINLET_WL_INTERFACE(data_source, "wl_data_source", 3, R, E)
#undef R
#undef E
#define R(X) X(start_drag, "?oo?ou") X(set_selection, "?ou") X(release, "2")
#define E(X)                                                                                                          \
    X(data_offer, "n", wayland::data_offer) X(enter, "uoff?o") X(leave, "") X(motion, "uff") X(drop, "")              \
    X(selection, "?o")
FINLET_WL_INTERFACE(data_device, "wl_data_device", 3, R, E)
#undef R
#undef E
#define R(X) X(create_data_source, "n") X(get_data_device, "no")
FINLET_WL_INTERFACE(data_device_manager, "wl_data_device_manager", 3, R, FINLET_WL_NONE)
#undef R

// ---- windows (xdg-shell) ----

#define R(X) X(destroy, "") X(create_positioner, "n") X(get_xdg_surface, "no") X(pong, "u")
#define E(X) X(ping, "u")
FINLET_WL_INTERFACE(wm_base, "xdg_wm_base", 6, R, E)
#undef R
#undef E
#define R(X)                                                                                                          \
    X(destroy, "") X(set_size, "ii") X(set_anchor_rect, "iiii") X(set_anchor, "u") X(set_gravity, "u")                \
    X(set_constraint_adjustment, "u") X(set_offset, "ii") X(set_reactive, "3") X(set_parent_size, "3ii")              \
    X(set_parent_configure, "3u")
FINLET_WL_INTERFACE(positioner, "xdg_positioner", 6, R, FINLET_WL_NONE)
#undef R
#define R(X)                                                                                                          \
    X(destroy, "") X(get_toplevel, "n") X(get_popup, "n?oo") X(set_window_geometry, "iiii") X(ack_configure, "u")
#define E(X) X(configure, "u")
FINLET_WL_INTERFACE(xdg_surface, "xdg_surface", 6, R, E)
#undef R
#undef E
#define R(X)                                                                                                          \
    X(destroy, "") X(set_parent, "?o") X(set_title, "s") X(set_app_id, "s") X(show_window_menu, "ouii")               \
    X(move, "ou") X(resize, "ouu") X(set_max_size, "ii") X(set_min_size, "ii") X(set_maximized, "")                   \
    X(unset_maximized, "") X(set_fullscreen, "?o") X(unset_fullscreen, "") X(set_minimized, "")
#define E(X) X(configure, "iia") X(close, "") X(configure_bounds, "4ii") X(wm_capabilities, "5a")
FINLET_WL_INTERFACE(toplevel, "xdg_toplevel", 6, R, E)
#undef R
#undef E
#define R(X) X(destroy, "") X(grab, "ou") X(reposition, "3ou")
#define E(X) X(configure, "iiii") X(popup_done, "") X(repositioned, "3u")
FINLET_WL_INTERFACE(popup, "xdg_popup", 6, R, E)
#undef R
#undef E
#define R(X) X(destroy, "") X(get_toplevel_decoration, "no")
FINLET_WL_INTERFACE(decoration_manager, "zxdg_decoration_manager_v1", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(destroy, "") X(set_mode, "u") X(unset_mode, "")
#define E(X) X(configure, "u")
FINLET_WL_INTERFACE(decoration, "zxdg_toplevel_decoration_v1", 1, R, E)
#undef R
#undef E
#define R(X) X(destroy, "") X(get_activation_token, "n") X(activate, "so")
FINLET_WL_INTERFACE(activation, "xdg_activation_v1", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(set_serial, "uo") X(set_app_id, "s") X(set_surface, "o") X(commit, "") X(destroy, "")
#define E(X) X(done, "s")
FINLET_WL_INTERFACE(activation_token, "xdg_activation_token_v1", 1, R, E)
#undef R
#undef E

// ---- scale, cursors ----

#define R(X) X(destroy, "") X(get_viewport, "no")
FINLET_WL_INTERFACE(viewporter, "wp_viewporter", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(destroy, "") X(set_source, "ffff") X(set_destination, "ii")
FINLET_WL_INTERFACE(viewport, "wp_viewport", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(destroy, "") X(get_fractional_scale, "no")
FINLET_WL_INTERFACE(fractional_scale_manager, "wp_fractional_scale_manager_v1", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(destroy, "")
#define E(X) X(preferred_scale, "u")
FINLET_WL_INTERFACE(fractional_scale, "wp_fractional_scale_v1", 1, R, E)
#undef R
#undef E
#define R(X) X(destroy, "") X(get_pointer, "no") X(get_tablet_tool_v2, "no")
FINLET_WL_INTERFACE(cursor_shape_manager, "wp_cursor_shape_manager_v1", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(destroy, "") X(set_shape, "uu")
FINLET_WL_INTERFACE(cursor_shape_device, "wp_cursor_shape_device_v1", 1, R, FINLET_WL_NONE)
#undef R

// ---- input methods ----

#define R(X) X(destroy, "") X(get_text_input, "no")
FINLET_WL_INTERFACE(text_input_manager, "zwp_text_input_manager_v3", 1, R, FINLET_WL_NONE)
#undef R
#define R(X)                                                                                                          \
    X(destroy, "") X(enable, "") X(disable, "") X(set_surrounding_text, "sii") X(set_text_change_cause, "u")          \
    X(set_content_type, "uu") X(set_cursor_rectangle, "iiii") X(commit, "")
#define E(X)                                                                                                          \
    X(enter, "o") X(leave, "o") X(preedit_string, "?sii") X(commit_string, "?s") X(delete_surrounding_text, "uu")     \
    X(done, "u")
FINLET_WL_INTERFACE(text_input, "zwp_text_input_v3", 1, R, E)
#undef R
#undef E

// ---- pens (tablets) ----

#define R(X) X(get_tablet_seat, "no") X(destroy, "")
FINLET_WL_INTERFACE(tablet_manager, "zwp_tablet_manager_v2", 1, R, FINLET_WL_NONE)
#undef R
#define R(X) X(destroy, "")
#define E(X) X(name, "s") X(id, "uu") X(path, "s") X(done, "") X(removed, "")
FINLET_WL_INTERFACE(tablet, "zwp_tablet_v2", 1, R, E)
#undef R
#undef E
#define R(X) X(set_cursor, "u?oii") X(destroy, "")
#define E(X)                                                                                                          \
    X(type, "u") X(hardware_serial, "uu") X(hardware_id_wacom, "uu") X(capability, "u") X(done, "") X(removed, "")    \
    X(proximity_in, "uoo") X(proximity_out, "") X(down, "u") X(up, "") X(motion, "ff") X(pressure, "u")               \
    X(distance, "u") X(tilt, "ff") X(rotation, "f") X(slider, "i") X(wheel, "fi") X(button, "uuu") X(frame, "u")
FINLET_WL_INTERFACE(tablet_tool, "zwp_tablet_tool_v2", 1, R, E)
#undef R
#undef E
/* The buttons beside a tablet, of which Finlet makes nothing. But each object that an event brings
   has to be made. */
#define R(X) X(set_feedback, "su") X(destroy, "")
#define E(X) X(source, "u") X(angle, "f") X(stop, "") X(frame, "u")
FINLET_WL_INTERFACE(pad_ring, "zwp_tablet_pad_ring_v2", 1, R, E)
#undef E
#define E(X) X(source, "u") X(position, "u") X(stop, "") X(frame, "u")
FINLET_WL_INTERFACE(pad_strip, "zwp_tablet_pad_strip_v2", 1, R, E)
#undef R
#undef E
#define R(X) X(destroy, "")
#define E(X)                                                                                                          \
    X(buttons, "a") X(ring, "n", pad_ring) X(strip, "n", pad_strip) X(modes, "u") X(done, "") X(mode_switch, "uuu")
FINLET_WL_INTERFACE(pad_group, "zwp_tablet_pad_group_v2", 1, R, E)
#undef R
#undef E
#define R(X) X(set_feedback, "usu") X(destroy, "")
#define E(X)                                                                                                          \
    X(group, "n", pad_group) X(path, "s") X(buttons, "u") X(done, "") X(button, "uuu") X(enter, "uoo")                \
    X(leave, "uo") X(removed, "")
FINLET_WL_INTERFACE(tablet_pad, "zwp_tablet_pad_v2", 1, R, E)
#undef R
#undef E
#define R(X) X(destroy, "")
#define E(X) X(tablet_added, "n", tablet) X(tool_added, "n", tablet_tool) X(pad_added, "n", tablet_pad)
FINLET_WL_INTERFACE(tablet_seat, "zwp_tablet_seat_v2", 1, R, E)
#undef R
#undef E

/* Every interface above. */
inline constexpr const Interface *all_interfaces[] = {
    &registry::interface, &callback::interface, &compositor::interface, &surface::interface,
    &subcompositor::interface, &subsurface::interface, &shm::interface, &shm_pool::interface, &buffer::interface,
    &output::interface, &seat::interface, &pointer::interface, &keyboard::interface, &touch::interface,
    &data_offer::interface, &data_source::interface, &data_device::interface, &data_device_manager::interface,
    &wm_base::interface, &positioner::interface, &xdg_surface::interface, &toplevel::interface, &popup::interface,
    &decoration_manager::interface, &decoration::interface, &activation::interface, &activation_token::interface,
    &viewporter::interface, &viewport::interface, &fractional_scale_manager::interface,
    &fractional_scale::interface, &cursor_shape_manager::interface, &cursor_shape_device::interface,
    &text_input_manager::interface, &text_input::interface, &tablet_manager::interface, &tablet::interface,
    &tablet_tool::interface, &pad_ring::interface, &pad_strip::interface, &pad_group::interface,
    &tablet_pad::interface, &tablet_seat::interface,
};

// ---- the functions ----

/* Called for every event of an object: what was given with it, the object, the event's number. */
using Dispatcher = int (*)(const void *, void *, std::uint32_t, const Message *, Argument *);

#define FINLET_WAYLAND_CLIENT(X)                                                                                      \
    X(Display *, wl_display_connect, (const char *))                                                                  \
    X(void, wl_display_disconnect, (Display *))                                                                       \
    X(int, wl_display_get_fd, (Display *))                                                                            \
    X(int, wl_display_flush, (Display *))                                                                             \
    X(int, wl_display_roundtrip, (Display *))                                                                         \
    X(int, wl_display_dispatch_pending, (Display *))                                                                  \
    X(int, wl_display_prepare_read, (Display *))                                                                      \
    X(int, wl_display_read_events, (Display *))                                                                       \
    X(void, wl_display_cancel_read, (Display *))                                                                      \
    X(Queue *, wl_display_create_queue, (Display *))                                                                  \
    X(void, wl_event_queue_destroy, (Queue *))                                                                        \
    X(int, wl_display_prepare_read_queue, (Display *, Queue *))                                                       \
    X(int, wl_display_dispatch_queue_pending, (Display *, Queue *))                                                   \
    X(void, wl_proxy_marshal_array, (Proxy *, std::uint32_t, Argument *))                                             \
    X(Proxy *, wl_proxy_marshal_array_constructor_versioned,                                                          \
      (Proxy *, std::uint32_t, Argument *, const Interface *, std::uint32_t))                                         \
    X(int, wl_proxy_add_dispatcher, (Proxy *, Dispatcher, const void *, void *))                                      \
    X(std::uint32_t, wl_proxy_get_version, (Proxy *))                                                                 \
    X(void, wl_proxy_destroy, (Proxy *))                                                                              \
    X(void *, wl_proxy_create_wrapper, (void *))                                                                      \
    X(void, wl_proxy_wrapper_destroy, (void *))                                                                       \
    X(void, wl_proxy_set_queue, (Proxy *, Queue *))

struct CursorTheme;
struct CursorImage {
    std::uint32_t width, height, hot_x, hot_y, delay;
};
struct ThemeCursor {
    unsigned count;
    CursorImage **images;
    char *name;
};
#define FINLET_WAYLAND_CURSOR(X)                                                                                      \
    X(CursorTheme *, wl_cursor_theme_load, (const char *, int, Proxy *))                                              \
    X(void, wl_cursor_theme_destroy, (CursorTheme *))                                                                 \
    X(ThemeCursor *, wl_cursor_theme_get_cursor, (CursorTheme *, const char *))                                       \
    X(Proxy *, wl_cursor_image_get_buffer, (CursorImage *))

struct XkbContext;
struct XkbKeymap;
struct XkbState;
struct ComposeTable;
struct ComposeState;
#define FINLET_WAYLAND_XKB(X)                                                                                         \
    X(XkbContext *, xkb_context_new, (int))                                                                           \
    X(void, xkb_context_unref, (XkbContext *))                                                                        \
    X(XkbKeymap *, xkb_keymap_new_from_string, (XkbContext *, const char *, int, int))                                \
    X(void, xkb_keymap_unref, (XkbKeymap *))                                                                          \
    X(int, xkb_keymap_key_repeats, (XkbKeymap *, std::uint32_t))                                                      \
    X(int, xkb_keymap_key_get_syms_by_level,                                                                          \
      (XkbKeymap *, std::uint32_t, std::uint32_t, std::uint32_t, const std::uint32_t **))                             \
    X(XkbState *, xkb_state_new, (XkbKeymap *))                                                                       \
    X(void, xkb_state_unref, (XkbState *))                                                                            \
    X(int, xkb_state_update_mask,                                                                                     \
      (XkbState *, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t))         \
    X(int, xkb_state_mod_name_is_active, (XkbState *, const char *, int))                                             \
    X(std::uint32_t, xkb_state_key_get_layout, (XkbState *, std::uint32_t))                                           \
    X(std::uint32_t, xkb_state_key_get_one_sym, (XkbState *, std::uint32_t))                                          \
    X(int, xkb_state_key_get_utf8, (XkbState *, std::uint32_t, char *, std::size_t))                                  \
    X(std::uint32_t, xkb_keysym_to_utf32, (std::uint32_t))                                                            \
    X(ComposeTable *, xkb_compose_table_new_from_locale, (XkbContext *, const char *, int))                           \
    X(void, xkb_compose_table_unref, (ComposeTable *))                                                                \
    X(ComposeState *, xkb_compose_state_new, (ComposeTable *, int))                                                   \
    X(void, xkb_compose_state_unref, (ComposeState *))                                                                \
    X(int, xkb_compose_state_feed, (ComposeState *, std::uint32_t))                                                   \
    X(void, xkb_compose_state_reset, (ComposeState *))                                                                \
    X(int, xkb_compose_state_get_status, (ComposeState *))                                                            \
    X(int, xkb_compose_state_get_utf8, (ComposeState *, char *, std::size_t))

struct Client {
#define X(result, name, parameters) result(*name) parameters = nullptr;
    FINLET_WAYLAND_CLIENT(X)
    FINLET_WAYLAND_CURSOR(X)
    FINLET_WAYLAND_XKB(X)
#undef X
    bool cursors = false, xkb = false;    // what there is beside the client library

    /* Whether Wayland's client library is there. (The libraries stay loaded.) */
    bool load(bool all_of_them = true) {
        auto open = [](const char *name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); };
        void *library = nullptr;
        bool all = true;
#define X(result, name, parameters)                                              \
    name = reinterpret_cast<result(*) parameters>(dlsym(library, #name));        \
    all = all && name;
        if (!(library = open("libwayland-client.so.0"))) return false;
        FINLET_WAYLAND_CLIENT(X)
        if (!all || !all_of_them) return all;
        if ((library = open("libwayland-cursor.so.0"))) {
            FINLET_WAYLAND_CURSOR(X)
            cursors = all;
        }
        all = true;
        if ((library = open("libxkbcommon.so.0"))) {
            FINLET_WAYLAND_XKB(X)
            xkb = all;
        }
#undef X
        return true;
    }

    void send(Proxy *to, std::uint32_t request, std::initializer_list<Argument> arguments = {}) const {
        Argument a[8];
        std::copy(arguments.begin(), arguments.end(), a);
        wl_proxy_marshal_array(to, request, a);
    }
    /* A request that makes an object, for which an Argument() stands among the arguments. */
    Proxy *make(Proxy *by, std::uint32_t request, const Interface &what, std::initializer_list<Argument> arguments,
                std::uint32_t version = 0) const {
        Argument a[8];
        std::copy(arguments.begin(), arguments.end(), a);
        return wl_proxy_marshal_array_constructor_versioned(by, request, a, &what,
                                                            version ? version : wl_proxy_get_version(by));
    }
};

/*
 * Keeps a renderer's loop to the screen's pace: before a frame it waits until the last one was
 * shown. The drivers do that too, but they wait for ever while a window is hidden.
 */
class Pace {
public:
    Pace() = default;
    ~Pace() {
        while (!known_.empty()) forget(known_.back()->surface);
        if (queue_) wl_.wl_event_queue_destroy(queue_);
    }
    Pace(const Pace &) = delete;
    Pace &operator=(const Pace &) = delete;

    bool start(void *display) {
        if (!wl_.load(false)) return false;
        display_ = static_cast<Display *>(display);
        queue_ = wl_.wl_display_create_queue(display_);
        return queue_ != nullptr;
    }
    /* Right before the frame is given to the compositor. */
    void frame(void *window) {
        auto *surface = static_cast<Proxy *>(window);
        auto it = std::find_if(known_.begin(), known_.end(), [&](const auto &k) { return k->surface == surface; });
        if (it == known_.end()) {
            auto made = std::make_unique<Known>();
            made->pace = this;
            made->surface = surface;
            // (By a second handle, whose events come to our queue.)
            made->wrapper = static_cast<Proxy *>(wl_.wl_proxy_create_wrapper(surface));
            if (!made->wrapper) return;
            wl_.wl_proxy_set_queue(made->wrapper, queue_);
            it = known_.insert(known_.end(), std::move(made));
        }
        Known &k = **it;
        if (k.callback) wait(k);
        if (k.callback) return;    // hidden: that one is still to come
        k.callback = wl_.make(k.wrapper, surface::frame, callback::interface, {Argument()});
        if (k.callback) wl_.wl_proxy_add_dispatcher(k.callback, shown, &k, nullptr);
    }
    /* Before the window goes. */
    void forget(void *window) {
        std::erase_if(known_, [&](const auto &k) {
            if (k->surface != window) return false;
            if (k->callback) wl_.wl_proxy_destroy(k->callback);
            wl_.wl_proxy_wrapper_destroy(k->wrapper);
            return true;
        });
    }

private:
    struct Known {
        Pace *pace = nullptr;
        Proxy *surface = nullptr, *wrapper = nullptr, *callback = nullptr;
    };
    static int shown(const void *what, void *, std::uint32_t, const Message *, Argument *) {
        auto *k = static_cast<Known *>(const_cast<void *>(what));
        k->pace->wl_.wl_proxy_destroy(k->callback);
        k->callback = nullptr;
        return 0;
    }
    static double now() {
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_nsec) * 1.0e-9;
    }
    void wait(Known &k) {
        const double end = now() + 0.1;
        while (k.callback) {
            if (wl_.wl_display_prepare_read_queue(display_, queue_) != 0) {
                if (wl_.wl_display_dispatch_queue_pending(display_, queue_) < 0) return;
                continue;
            }
            wl_.wl_display_flush(display_);
            pollfd file{wl_.wl_display_get_fd(display_), POLLIN, 0};
            const double left = end - now();
            if (left <= 0.0 || ::poll(&file, 1, static_cast<int>(left * 1000.0) + 1) <= 0) {
                wl_.wl_display_cancel_read(display_);
                if (left <= 0.0) return;
            } else if (wl_.wl_display_read_events(display_) < 0) {
                return;
            }
            if (wl_.wl_display_dispatch_queue_pending(display_, queue_) < 0) return;
        }
    }

    Client wl_;
    Display *display_ = nullptr;
    Queue *queue_ = nullptr;
    Vector<std::unique_ptr<Known>> known_;
};

}  // namespace finlet::wayland

#endif
