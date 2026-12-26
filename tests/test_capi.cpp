/* The C API as another language uses it: a program without windows, controls that call back, and
   everything a mistake there may do to Finlet. */
#include "finlet.h"

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "check.hpp"
#include "font.hpp"

namespace {
struct Host {
    std::vector<std::string> heard;
    std::map<long long, int> gone;
    long long destroy_on_click = 0;
    int drawn = 0, frames = 0;
    bool keep_open = false;
} host;

int on_event(long long control, long long user, const fin_event *e) {
    if (e->kind == FIN_CLICK) {
        host.heard.push_back("click " + std::to_string(user));
        if (control == host.destroy_on_click) fin_control_destroy(control);
        return 1;
    }
    if (e->kind == FIN_TEXT || e->kind == FIN_COMPOSITION) {
        host.heard.push_back(e->text);
        return 1;
    }
    if (e->kind == FIN_KEY) host.heard.push_back(std::string("key ") + fin_key_name(e->key));
    return e->kind == FIN_DOWN;
}
fin_vec2 on_measure(long long, long long, float) { return {80.0f, 20.0f}; }
void on_arrange(long long control, long long, float x, float y, float w, float) {
    if (control) fin_place(host.destroy_on_click, x + 1.0f, y + 2.0f, w * 0.5f, 10.0f);
}
void on_draw(long long control, long long, float w, float h, int) {
    ++host.drawn;
    fin_draw_box(control, 0, 0, w, h, 0, -1);
    fin_draw_rect(0, 0, w, h, 3, 0x808080ff);
    fin_draw_save();
    fin_draw_move(5, 5);
    fin_draw_text_box(0, 14, "text", 0, 0, w, h, 0xffffffff, FIN_MIDDLE, FIN_MIDDLE, FIN_TEXT_SHORTEN);
    fin_draw_restore();
}
int on_has_point(long long, long long, float x, float) { return x < 10.0f; }
void on_destroyed(long long, long long user) { ++host.gone[user]; }
int on_shortcut(long long, long long user, int) {
    host.heard.push_back("shortcut " + std::to_string(user));
    return 1;
}
int on_app(int what, int) {
    if (what == FIN_APP_FRAME) ++host.frames;
    return what == FIN_APP_CLOSE && host.keep_open;
}

/* A program of 200 x 100, for the time of a test. */
struct Program {
    Program() {
        host = {};
        fin_callbacks(on_event, on_measure, on_arrange, on_draw, on_has_point, on_destroyed, on_shortcut, on_app);
        CHECK(fin_open_test(200, 100, 1));
    }
    ~Program() { fin_end(); }
    static void press(int kind, float x, float y) {
        fin_event e{};
        e.kind = kind;
        e.x = x;
        e.y = y;
        e.button = kind == FIN_IN_MOVE ? 0 : 1;
        fin_test_send(&e);
    }
    static void click(float x, float y) {
        press(FIN_IN_MOVE, x, y);
        press(FIN_IN_DOWN, x, y);
        press(FIN_IN_UP, x, y);
    }
};
constexpr int usual = FIN_CALL_EVENT | FIN_CALL_MEASURE | FIN_CALL_DRAW;
}  // namespace

TEST(c_api_calls_without_a_program_do_nothing) {
    CHECK(fin_control_new(0, 0, 0) == 0);
    CHECK(!fin_set(1, FIN_SIZE, 1, 1, 0, 0));
    CHECK(fin_get(1, FIN_RECT).c == 0.0f);
    CHECK(fin_bitmap_new(4, 4, 1) == 0);
    fin_draw_rect(0, 0, 1, 1, 0, 0);
    fin_draw_text(0, 14, "x", 0, 0, 0);
    CHECK(!fin_test_frame(0));
    fin_end();
}

TEST(c_api_controls_call_back) {
    Program program;
    const long long a = fin_control_new(FIN_LAYOUT_PLACE, usual, 1), b = fin_control_new(FIN_LAYOUT_PLACE, usual, 2);
    const long long row = fin_control_new(FIN_LAYOUT_FLEX, 0, 3);
    CHECK(a && b && row);
    CHECK(fin_control_add(row, a, -1) && fin_control_add(row, b, 0));
    CHECK(!fin_control_add(a, row, -1));      // into its own child
    CHECK(fin_control_parent(a) == row);
    CHECK(fin_set(a, FIN_FOCUSABLE, 1, 0, 0, 0));
    CHECK(!fin_set(a, FIN_GROW, -1, 0, 0, 0) && !fin_set(a, 9999, 0, 0, 0, 0));
    CHECK(fin_root_add(row, 0) && fin_window_of(a) == 0);
    CHECK(fin_test_frame(0));
    CHECK(host.drawn == 2 && host.frames == 1);
    CHECK(fin_get(b, FIN_RECT).a == 0.0f && fin_get(a, FIN_RECT).a == 80.0f);
    CHECK(fin_test_triangles(0) > 0);

    program.click(90, 10);
    CHECK(host.heard == std::vector<std::string>{"click 1"});
    CHECK(fin_focus(a) && fin_focused(0) == a);
    fin_event e{};
    e.kind = FIN_IN_TEXT;
    e.text = "\xe6\x97\xa5";
    CHECK(fin_test_send(&e));
    e.kind = FIN_IN_KEY_DOWN;
    e.text = nullptr;
    e.key = fin_key("f5");
    fin_test_send(&e);
    CHECK(host.heard.size() == 3 && host.heard[1] == "\xe6\x97\xa5" && host.heard[2] == "key f5");
    const long long s = fin_shortcut(0, fin_key("f6"), 0, 0, 7);
    e.key = fin_key("f6");
    CHECK(s && fin_test_send(&e) && host.heard.back() == "shortcut 7");
    CHECK(fin_shortcut_remove(s) && !fin_shortcut_remove(s));

    fin_vec2 at{};
    CHECK(fin_pointer_at(a, 0, &at) && at.x == 10.0f && at.y == 10.0f);
    CHECK(!fin_pointer_at(a, 5, &at) && !fin_pointer_at(12345, 0, &at) && !fin_pointer_at(a, 0, nullptr));

    // One that ends itself in its own handler, and then the rest with their parent.
    host.destroy_on_click = b;
    program.click(5, 5);
    CHECK(!fin_control_exists(b) && host.gone[2] == 1);
    CHECK(fin_control_destroy(row) && host.gone[1] == 1 && host.gone[3] == 1);
    CHECK(!fin_control_exists(a) && fin_get(a, FIN_RECT).c == 0.0f && !fin_control_destroy(a));
    fin_test_frame(1);
}

TEST(c_api_arrange_and_has_point) {
    Program program;
    const long long box = fin_control_new(FIN_LAYOUT_CUSTOM, FIN_CALL_ARRANGE, 1);
    const long long in = fin_control_new(FIN_LAYOUT_PLACE, usual | FIN_CALL_HAS_POINT, 2);
    host.destroy_on_click = in;      // (what on_arrange places)
    fin_control_add(box, in, -1);
    fin_set(box, FIN_ANCHOR, 0, 0, 1, 1);
    fin_root_add(box, 0);
    fin_test_frame(0);
    const fin_four r = fin_get(in, FIN_RECT);
    CHECK(r.a == 1.0f && r.b == 2.0f && r.c == 100.0f && r.d == 10.0f);
    program.press(FIN_IN_MOVE, 5, 5);
    CHECK(fin_hovered(0) == in);
    program.press(FIN_IN_MOVE, 50, 5);
    CHECK(fin_hovered(0) != in);
}

TEST(c_api_windows_close_when_the_program_says_so) {
    Program program;
    const int w = fin_window_open("second", 0, 0, 80, 60, 0, 0);
    CHECK(w > 0 && fin_window_exists(w) && fin_window_size(w).x == 80.0f);
    const long long c = fin_control_new(FIN_LAYOUT_PLACE, usual, 1);
    CHECK(fin_root_add(c, w) && fin_window_of(c) == w);
    CHECK(fin_window_close(w) && !fin_window_exists(w));
    CHECK(fin_window_of(c) < 0 && fin_control_exists(c));
    CHECK(!fin_window_close(w) && !fin_root_add(c, 99));
}

TEST(c_api_popups_need_a_screen_and_a_parent) {
    Program program;
    CHECK(!fin_can_popup() && !fin_window_open("", 0, 0, 80, 60, 0, FIN_WINDOW_POPUP));
    const fin_four inside = fin_window_work_area(0);
    CHECK(inside.a == 0.0f && inside.c == fin_window_size(0).x);
    fin_test_screen(-10, -20, 300, 200);
    const fin_four r = fin_window_work_area(0);
    CHECK(r.a == -10.0f && r.b == -20.0f && r.c == 300.0f && r.d == 200.0f);
    CHECK(fin_can_popup() && !fin_window_open("", 0, 0, 80, 60, 99, FIN_WINDOW_POPUP));
    const int w = fin_window_open("", 0, 0, 80, 60, 0, FIN_WINDOW_POPUP);
    CHECK(w > 0 && fin_window_close(w));
}

TEST(c_api_places_of_windows) {
    Program program;
    CHECK(!fin_can_place());
    fin_test_screen(0, 0, 500, 400);
    CHECK(fin_can_place());
    const int a = fin_window_open("a", 30, 40, 80, 60, 0, FIN_WINDOW_TOOL);
    const int b = fin_window_open("b", 5, 6, 80, 60, a, FIN_WINDOW_TOOL);
    fin_vec2 at{1, 2};
    CHECK(fin_window_map(b, 0, &at) && at.x == 36.0f && at.y == 48.0f);
    CHECK(fin_window_map(0, b, &at) && at.x == 1.0f && at.y == 2.0f);
    CHECK(fin_window_work_area(a).a == -30.0f && fin_window_work_area(a).b == -40.0f);
    fin_window_place(a, 100, 50, 90, 70);
    CHECK(fin_window_map(a, 0, &at) && at.x == 101.0f && at.y == 52.0f && fin_window_size(a).x == 90.0f);
    CHECK(!fin_window_map(a, 99, &at) && !fin_window_map(a, 0, nullptr) && at.x == 101.0f);
}

TEST(c_api_styles) {
    Program program;
    const long long c = fin_control_new(FIN_LAYOUT_PLACE, usual, 1);
    CHECK(fin_set_type(c, fin_name("Button")) && fin_set_classes(c, "primary wide"));
    CHECK(fin_style_set_number(c, fin_name("radius"), 9) && fin_style_number(c, fin_name("radius"), 0, -1, 0) == 9.0f);
    CHECK(fin_style_clear(c, fin_name("radius")) && fin_style_number(c, fin_name("radius"), 0, -1, 0) != 9.0f);
    CHECK(fin_style_number(c, fin_name("no such value"), 0, -1, 3) == 3.0f);
    CHECK(!fin_theme_parse("{", 0) && *fin_error());
    const int theme = fin_theme_parse(R"({"format": "finlet.theme", "version": 1, "rules": {"Button": {"background": "#ff0000"}}})", 0);
    CHECK(theme && fin_set_theme(c, theme));
    CHECK(fin_style_color(c, fin_name("background"), 0, -1, 0) == 0xff0000ffu);
    CHECK(!fin_set_theme(c, 999));
}

TEST(c_api_bitmaps) {
    Program program;
    const int b = fin_bitmap_new(8, 8, 1);
    CHECK(b && fin_bitmap_width(b) == 8);
    fin_bitmap_fill(b, 0, 0, 1 << 20, 1 << 20, 0x336699ffu, FIN_BLEND_REPLACE);
    CHECK(fin_bitmap_pixel(b, 7, 7) == 0x336699ffu && fin_bitmap_pixel(b, 8, 0) == 0 && fin_bitmap_pixel(b, -1, 0) == 0);
    unsigned char part[2 * 2 * 4] = {};
    CHECK(fin_bitmap_read(b, 6, 6, 2, 2, part) && part[0] == 0x33 && part[15] == 0xff);
    CHECK(!fin_bitmap_read(b, 7, 7, 2, 2, part) && !fin_bitmap_write(b, -1, 0, 2, 2, part));
    CHECK(!fin_bitmap_read(b, 0, 0, 1 << 30, 1 << 30, part) && !fin_bitmap_read(b, 0, 0, -1, -1, part));
    fin_brush(0xff0000ffu, 1, 0.1f, 1, FIN_BLEND_NORMAL);
    fin_bitmap_stroke(b, -100, 4, 4, 100, 4, 4, 0);
    CHECK(fin_bitmap_pixel(b, 4, 4) == 0xff0000ffu);
    fin_bitmap_stroke(b, 0, 0, NAN, INFINITY, 0, 4, 0);
    fin_bitmap_blend(b, 2, 2, b, 0, 0, 8, 8, 0.5f, FIN_BLEND_NORMAL);      // onto itself
    CHECK(fin_bitmap_free(b) && !fin_bitmap_free(b) && fin_bitmap_pixel(b, 0, 0) == 0);
}

TEST(c_api_a_bitmap_as_base64) {
    Program program;
    for (int width = 1; width < 6; ++width) {    // (for each length of the last group)
        int b = fin_bitmap_new(width, 2, 1);
        fin_bitmap_fill(b, 0, 0, width, 1, 0x336699ffu, FIN_BLEND_REPLACE);
        const char *text = fin_bitmap_base64(b);
        CHECK(text && std::string(text).size() % 4 == 0);
        const std::string kept = text ? text : "";
        int c = fin_bitmap_from_base64(kept.c_str(), 1);
        CHECK(fin_bitmap_width(c) == width && fin_bitmap_height(c) == 2);
        CHECK(fin_bitmap_pixel(c, width - 1, 0) == 0x336699ffu && fin_bitmap_pixel(c, 0, 1) == 0);
        CHECK(fin_bitmap_from_base64((kept.substr(0, 8) + "\n" + kept.substr(8)).c_str(), 1) != 0);
        CHECK(fin_bitmap_from_base64(kept.substr(0, kept.size() / 2).c_str(), 1) == 0);
    }
    for (const char *wrong : {"", "A", "AAAA", "A=AA", "iVBO*w0K", "===="}) CHECK(fin_bitmap_from_base64(wrong, 1) == 0);
    CHECK(fin_bitmap_from_base64(nullptr, 1) == 0 && !fin_bitmap_base64(99));
}

TEST(c_api_text) {
    Program program;
    int out[4] = {};
    CHECK(fin_text_lines(0, 14, "one\ntwo\nthree", 0, out, 4) == 3);
    CHECK(out[0] == 0 && out[1] == 3 && out[2] == 4 && out[3] == 7);
    CHECK(fin_text_width(0, 14, "") == 0.0f);
    CHECK(fin_text_offset(0, 14, "abc", 1e9f) == 3);
    CHECK(fin_font_load("no such file", 0) == 0);
    std::vector<std::uint8_t> file = test_font::latin();
    int size = static_cast<int>(file.size());
    int font = fin_font_decode(file.data(), size, 0);
    CHECK(font != 0 && fin_text_width(font, 10, "H") == 6.0f);
    file.assign(file.size(), 0);    // it has its own copy
    CHECK(fin_text_width(font, 10, "Hx") == 10.0f);
    CHECK(fin_font_decode(file.data(), size, 0) == 0);
    CHECK(fin_font_decode(nullptr, 5, 0) == 0 && fin_font_decode(file.data(), 0, 0) == 0);
}

TEST(c_api_an_end_in_a_callback_waits) {
    constexpr int kinds[] = {FIN_DOWN, FIN_CLICK};
    for (int kind : kinds) {
        Program program;
        static int end_on;
        static bool found;
        end_on = kind;
        found = true;
        fin_callbacks(
            [](long long c, long long, const fin_event *e) {
                if (e->kind != end_on) return 1;
                fin_end();
                // No program is there from now on, nor can one be made yet.
                found = fin_control_exists(c) || fin_open_test(10, 10, 1) || fin_step(0) || fin_window_exists(0);
                fin_end();
                return 0;
            },
            on_measure, on_arrange, on_draw, on_has_point, on_destroyed, on_shortcut, on_app);
        const long long c = fin_control_new(FIN_LAYOUT_PLACE, usual, 7);
        fin_set(c, FIN_ANCHOR, 0, 0, 1, 1);
        CHECK(fin_root_add(c, 0) && fin_test_frame(0.1));
        const int frames = host.frames, drawn = host.drawn;
        Program::click(5, 5);
        CHECK(!found && host.gone[7] == 1);
        CHECK(!fin_test_frame(0.2) && host.frames == frames && host.drawn == drawn);
        CHECK(fin_open_test(10, 10, 1));    // another
    }
}

namespace {
std::vector<std::string> told;
void on_told(long long, long long user, int what, double a, double b, const char *text) {
    told.push_back(std::to_string(user) + " " + std::to_string(what) + " " + std::to_string(std::lround(a * 100.0)) + " " +
                   std::to_string(std::lround(b)) + " " + text);
}
}  // namespace

std::vector<std::string> moves;
void on_moved(long long motion, double way, int over) {
    moves.push_back(std::to_string(motion) + " " + std::to_string(std::lround(way * 100.0)) + " " + std::to_string(over));
}

TEST(c_api_motion) {
    Program p;
    moves.clear();
    fin_motion_callback(on_moved);
    const long long c = fin_control_new(FIN_LAYOUT_PLACE, 0, 0);
    fin_root_add(c, 0);
    const long long a = fin_motion_start(c, FIN_SHIFT, 10, 20, 1.0, FIN_EASE_LINEAR, 0, 1, 0);
    const long long b = fin_motion_start(c, -1, 0, 0, 0.5, FIN_EASE_LINEAR, 0, 1, 0);
    CHECK(a && b && !fin_motion_start(c, FIN_Z, 1, 0, 1, 0, 0, 1, 0) && !fin_motion_start(c, -1, 0, 0, 1, 99, 0, 1, 0));
    fin_test_frame(1.0);
    fin_test_frame(1.25);
    CHECK_EQ(fin_get(c, FIN_SHIFT).b, 5.0f);
    fin_test_frame(2.0);
    const std::string na = std::to_string(a), nb = std::to_string(b);
    CHECK((moves == std::vector<std::string>{nb + " 0 0", nb + " 50 0", na + " 100 1", nb + " 100 0", nb + " 100 1"}));
    CHECK(!fin_motion_stop(a));
    fin_motion_allow(0);
    fin_motion_start(c, FIN_OPACITY, 0.5f, 0, 9.0, FIN_EASE_IN, 5.0, 1, 0);
    fin_test_frame(2.1);
    CHECK_EQ(fin_get(c, FIN_OPACITY).a, 0.5f);
    CHECK_EQ(fin_ease(FIN_EASE_IN_OUT, 0.5f), 0.5f);
    fin_motion_callback(nullptr);
}

TEST(c_api_gradients_and_shadows) {
    Program p;
    const long long c = fin_control_new(FIN_LAYOUT_PLACE, 0, 0);
    const int background = fin_name("background"), shadow = fin_name("shadow");
    CHECK(fin_style_set_json(c, background, R"({"gradient": ["#4060ff", "#20308f"], "to": [1, 0]})"));
    CHECK(fin_style_set_json(c, shadow, R"({"color": "#00000060", "blur": 12})"));
    CHECK(fin_style_set_json(c, shadow, "null"));
    CHECK(!fin_style_set_json(c, shadow, "\"#000000\""));
    CHECK(std::string(fin_error()) == "shadow cannot be that");
    CHECK(!fin_style_set_json(c, background, "{\"gradient\": 3}"));
    CHECK(std::string(fin_error()) == "a gradient has 2 to 4 colours");
    CHECK(!fin_style_set_json(0, background, "null"));
}

namespace {
std::vector<std::string> rows_drawn;
double ask_row(long long, long long user, int what, int row, double width) {
    if (what == FIN_ROWS_COUNT) return 5.0 + static_cast<double>(user);
    if (what == FIN_ROWS_WIDTH) return 0.0;
    return width > 0.0 ? 10.0 * (row + 1) : 0.0;
}
void draw_row(long long control, long long, int row, float x, float y, float w, float h, long long states) {
    rows_drawn.push_back(std::to_string(row) + " " + std::to_string(static_cast<int>(y)) + " " + std::to_string(static_cast<int>(h)));
    fin_list_own_row(control, row, x, y, w, h, states);
}
}  // namespace

TEST(c_api_lists) {
    Program p;
    told.clear();
    fin_widget_callback(on_told);
    fin_list_callback(ask_row, draw_row);
    const long long l = fin_widget_new("ListView", 0, 2);
    fin_root_add(l, 0);
    fin_set(l, FIN_SIZE, 100, 100, 0, 0);
    for (const char *text : {"a", "b", "c"}) CHECK(fin_list_add(l, text));
    CHECK(fin_list_changed(l, 0) && fin_list_count(l) == 3 && fin_list_chosen(l, 0) == -1);
    fin_widget_set(l, "multiple", 1);
    const int two[] = {2, 0};
    CHECK(fin_list_set_chosen(l, two, 2, 1));
    CHECK(fin_list_chosen(l, 0) == 0 && fin_list_chosen(l, 1) == 2 && fin_list_chosen(l, 2) == -1 && fin_list_current(l) == 1);
    fin_widget_set(l, "row_height", 20);
    CHECK_EQ(fin_list_chosen(l, 1), 2);    // (another field leaves the choice)
    CHECK(fin_list_cut(l, 1) && fin_list_changed(l, 1) && fin_list_count(l) == 1 && fin_list_chosen(l, 1) == -1);
    CHECK(fin_list_by_program(l, 1) && fin_list_count(l) == 7);
    fin_widget_set(l, "wrap", 1);
    fin_test_frame(1.0);
    fin_test_frame(1.1);
    CHECK(!rows_drawn.empty() && rows_drawn[0] == "0 0 10");
    CHECK(fin_list_row_top(l, 3) == 60.0f && fin_list_row_at(l, 59.0f) == 2);
    CHECK_EQ(fin_list_own_height(l, 0, 50.0f), 20.0f);
    told.clear();
    CHECK(fin_widget_do(l, "end", 0) && fin_widget_do(l, "activate", 6));
    CHECK_EQ(told.size(), 2);
    const long long inside = fin_list_rows(l), child = fin_control_new(FIN_LAYOUT_PLACE, 0, 0);
    CHECK(inside && fin_control_add(inside, child, -1));

    const long long t = fin_widget_new("TreeView", 0, 0);
    fin_root_add(t, 0);
    CHECK(fin_tree_add(t, "x", 1, 0) == -1);
    CHECK(fin_tree_add(t, "top", 0, 0) == 0 && fin_tree_add(t, "in", 1, 1) == 1 && fin_tree_add(t, "deep", 2, 0) == 2);
    CHECK(fin_tree_add(t, "last", 0, 0) == 3 && !fin_list_add(t, "no"));
    fin_list_changed(t, 0);
    CHECK(fin_list_count(t) == 2 && fin_tree_node(t, 1) == 3 && fin_tree_node(t, 2) == -1);
    CHECK(fin_tree_open(t, 0, 1) && fin_list_count(t) == 4 && fin_tree_node(t, 2) == 2 && !fin_tree_open(t, 9, 1));
    fin_list_set_chosen(t, two + 1, 1, 0);
    told.clear();
    fin_widget_do(t, "activate", 0);    // (opens and closes, too)
    CHECK(fin_list_count(t) == 2 && told.size() == 2);
    CHECK(!fin_list_cut(0, 0) && !fin_list_by_program(child, 1) && fin_tree_node(l, 0) == -1);
    fin_list_callback(nullptr, nullptr);
    fin_widget_callback(nullptr);
}

namespace {
std::vector<int> pressed;
}

TEST(c_api_menus) {
    Program p;
    told.clear();
    pressed.clear();
    fin_widget_callback(on_told);
    fin_menu_callback([](long long, int item) { pressed.push_back(item); });
    const auto put_together = [] {
        CHECK(fin_menu_add("One", "ctrl+o", 0, FIN_ITEM_CHECKED) == 0 && fin_menu_add("-", nullptr, 0, 0) == 1);
        CHECK(fin_menu_add("No", nullptr, 1, 0) == -1 && fin_menu_add("Off", nullptr, 0, FIN_ITEM_OFF) == 2);
        CHECK(fin_menu_add("More", nullptr, 0, FIN_ITEM_MENU) == 3 && fin_menu_add("Deep", nullptr, 1, 0) == 4);
    };
    const auto key = [](int k) {
        fin_event e{};
        e.kind = FIN_IN_KEY_DOWN;
        e.key = k;
        e.time = 1.0;
        fin_test_send(&e);
    };
    const long long l = fin_widget_new("Layer", 0, 5);
    CHECK(fin_popup_open(l, 0));
    put_together();
    CHECK(fin_layer_menu(l, 0, 0, 10, 10) && fin_layer_depth(l) == 1 && fin_layer_active(l) == 0);
    CHECK(fin_layer_line(l, 0, 2) && !fin_layer_line(l, 0, 3) && !fin_layer_line(l, 1, 0) && !fin_layer_popup(l, 1));
    for (int k : {fin_key("up"), fin_key("right")}) key(k);
    CHECK(fin_layer_depth(l) == 2 && fin_layer_active(l) == 1 && fin_layer_window(l, 1) == 0);
    key(fin_key("enter"));
    CHECK(!fin_control_exists(l) && pressed == std::vector<int>{4} && told.size() == 1);

    // One that the program puts together itself, in a window of its own on a small screen.
    const long long other = fin_widget_new("Layer", 0, 0), box = fin_control_new(FIN_LAYOUT_PLACE, 0, 0);
    fin_set(box, FIN_MIN_SIZE, 50, 300, 0, 0);
    fin_test_screen(-50, -50, 800, 600);
    fin_popup_open(other, 0);
    CHECK(fin_layer_put(other, box, 5, 5, 0, 10, 0) && fin_layer_popup(other, 0) == box);
    CHECK(fin_layer_window(other, 0) == 1 && fin_window_of(box) == 1 && fin_layer_place(other, 0).y == 15.0f);
    CHECK(fin_layer_active(other) == -1 && fin_widget_do(other, "close", 0) && !fin_window_exists(1));

    const long long bar = fin_widget_new("MenuBar", 0, 6), title = fin_menu_title(bar, "File");
    CHECK(title && fin_menu_opened(bar) == -1 && !fin_menu_layer(bar));
    fin_root_add(bar, 0);
    put_together();
    CHECK(fin_menu_give(bar, 0) && !fin_menu_give(bar, 1) && !fin_widget_do(bar, "open", 1));
    CHECK(fin_widget_do(bar, "open", 0) && fin_menu_opened(bar) == 0 && fin_layer_depth(fin_menu_layer(bar)) == 1);
    CHECK(fin_widget_do(fin_menu_layer(bar), "close", 0) && fin_menu_opened(bar) == -1);

    const long long d = fin_widget_new("ComboBox", 0, 7);
    fin_root_add(d, 0);
    CHECK(fin_list_add(d, "a") && fin_list_add(d, "b") && fin_list_add(d, "c") && fin_list_cut(d, 2) && fin_list_changed(d, 0));
    told.clear();
    fin_widget_do(d, "choose", 2);
    fin_widget_do(d, "choose", 1);
    CHECK(fin_widget_get(d, "selected") == 1.0 && told.size() == 1);
    CHECK(fin_widget_choose(d, "mine") && fin_widget_get(d, "selected") == -1.0 && told.size() == 2);
    CHECK(std::string(fin_widget_text(d, "value")) == "mine");
    fin_widget_set(d, "selected", 0);
    fin_widget_set(d, "selected", -1);
    CHECK(std::string(fin_widget_text(d, "value")).empty());

    told.clear();
    const long long asked = fin_widget_new("Dialog", 0, 8);
    CHECK(fin_widget_part(asked, FIN_PART_BODY) && !fin_widget_part(d, FIN_PART_BODY));
    CHECK(fin_widget_set_text(asked, "title", "Sure?") && fin_popup_open(asked, 0) && fin_widget_do(asked, "cancel", 0));
    CHECK(told.size() == 1 && !fin_control_exists(asked) && !fin_popup_open(asked, 0));
    const long long said = fin_toast("Saved", 1.0, 0);
    CHECK(fin_control_exists(said) && fin_set_tooltip(d, "tip") && !fin_set_tooltip(0, "tip"));
    fin_menu_callback(nullptr);
    fin_widget_callback(nullptr);
}

TEST(c_api_panes) {
    Program p;
    told.clear();
    fin_widget_callback(on_told);
    const auto panel = [] { return fin_control_new(FIN_LAYOUT_PLACE, 0, 0); };
    const long long split = fin_widget_new("Split", 0, 1), a = panel(), b = panel();
    fin_root_add(split, 0);
    fin_set(split, FIN_SIZE, 207, 100, 0, 0);
    CHECK(fin_split_add(split, a, 1, -1) && fin_split_add(split, b, 0, 60) && !fin_split_add(split, 0, 1, -1));
    fin_test_frame(0);
    CHECK(fin_split_get(split, 1, FIN_PANE_SHOWN) == 60.0 && fin_split_get(split, 1, FIN_PANE_WEIGHT) == 0.0);
    CHECK(fin_split_drag(split, 0, -10.0f) && told.size() == 1 && fin_split_get(split, 1, FIN_PANE_SIZE) == 70.0);
    CHECK(fin_split_set(split, 1, 0, 40) && !fin_split_set(split, 2, 1, -1) && !fin_split_drag(split, -1, 1.0f));
    CHECK(fin_split_get(split, 9, FIN_PANE_SHOWN) == 0.0 && fin_split_get(a, 0, FIN_PANE_SIZE) == 0.0);
    fin_control_destroy(a);
    fin_test_frame(0);
    CHECK(fin_split_get(split, 0, FIN_PANE_SHOWN) == 40.0);
    // Reading or setting one field leaves the panes alone.
    CHECK(fin_widget_set_text(split, "direction", "column") && fin_split_get(split, 0, FIN_PANE_SIZE) == 40.0);

    told.clear();
    const long long tabs = fin_widget_new("Tabs", 0, 2);
    const long long one = fin_widget_new("TabPage", 0, 3), two = fin_widget_new("TabPage", 0, 4);
    fin_root_add(tabs, 0);
    CHECK(fin_widget_set_text(one, "title", "One") && fin_closable(two, 1) && !fin_closable(tabs, 1));
    CHECK(fin_tabs_add(tabs, two, -1) && fin_tabs_add(tabs, one, 0) && !fin_tabs_add(tabs, b, -1));
    CHECK(fin_widget_get(tabs, "selected") == 1.0 && fin_widget_do(tabs, "choose", 0) && told.size() == 1);
    CHECK(fin_tabs_spot(tabs, 1).x == fin_tabs_spot(tabs, 0).y && fin_tabs_spot(tabs, 2).y == 0.0f);
    fin_set(tabs, FIN_SIZE, 1000, 100, 0, 0);
    fin_test_frame(0);
    const long long both[] = {one, two};
    CHECK(fin_tab_spot(tabs, both, 2, 1000, 1).x == fin_tabs_spot(tabs, 1).x && fin_tab_spot(b, nullptr, 2, 9, 0).y == 0.0f);
    fin_draw_tabs(tabs, both, 2, 0, 28, 100);    // (nothing is drawn now)
    fin_draw_divider(tabs, 1);
    CHECK(fin_tabs_remove(tabs, one) && !fin_control_exists(one) && fin_widget_get(tabs, "selected") == 0.0);

    told.clear();
    const long long fold = fin_widget_new("Collapsing", 0, 5);
    CHECK(fin_widget_part(fold, FIN_PART_HEADER) && fin_widget_part(fold, FIN_PART_BODY) && !fin_widget_part(fold, FIN_PART_BUTTONS));
    CHECK(fin_widget_do(fold, "toggle", 0) && fin_widget_get(fold, "open") == 1.0 && told.size() == 1);

    const long long inner = fin_widget_new("InnerWindow", 0, 6), body = fin_widget_part(inner, FIN_PART_BODY);
    fin_root_add(inner, 0);
    fin_set(inner, FIN_SIZE, 150, 100, 0, 0);
    CHECK(fin_closable(inner, 1) && fin_widget_set(inner, "folded", 1) && fin_widget_get(inner, "height") == 100.0);
    CHECK(fin_widget_set(inner, "height", 120) && fin_widget_set(inner, "folded", 0) && fin_get(inner, FIN_SIZE).b == 120.0f);
    CHECK(fin_widget_set_text(inner, "title", "W") && fin_widget_part(inner, FIN_PART_BODY) == body && fin_control_exists(body));
    CHECK(fin_widget_do(inner, "front", 0) && fin_inner_pull(inner, 1, 0, 10, 0) && !fin_inner_pull(fold, 1, 0, 10, 0));

    const long long zoom = fin_widget_new("ZoomView", 0, 7), first = panel(), then = panel();
    CHECK(fin_zoom_show(zoom, first) && fin_zoom_show(zoom, then) && !fin_control_exists(first));
    CHECK(fin_zoom_at(zoom, 2, 10, 0) && fin_widget_get(zoom, "zoom") == 2.0 && fin_widget_get(zoom, "view_x") == -10.0);
    CHECK(fin_widget_set(zoom, "view_y", 5) && fin_widget_get(zoom, "view_x") == -10.0 && fin_control_exists(then));
    CHECK(!fin_widget_set(zoom, "zoom", 0) && fin_widget_get(zoom, "zoom") == 2.0);
    fin_widget_callback(nullptr);
}

TEST(c_api_widgets) {
    Program p;
    told.clear();
    fin_widget_callback(on_told);
    CHECK_EQ(fin_widget_new("Nothing", 0, 1), 0);
    const long long root = fin_control_new(FIN_LAYOUT_PANEL, 0, 0);
    fin_root_add(root, 0);
    auto at = [root](long long c, float y) {
        fin_set(c, FIN_POSITION, 0, y, 0, 0);
        fin_set(c, FIN_SIZE, 100, 20, 0, 0);
        fin_control_add(root, c, -1);
        return c;
    };
    const long long button = at(fin_widget_new("Button", 0, 1), 0);
    const long long check = at(fin_widget_new("Checkbox", 0, 2), 20);
    const long long slider = at(fin_widget_new("Slider", 0, 3), 40);
    const long long radio = at(fin_widget_new("RadioButton", 0, 4), 60);

    CHECK(fin_widget_set_text(button, "text", "OK"));
    CHECK(std::string(fin_widget_text(button, "text")) == std::string("OK"));
    CHECK(fin_widget_set(check, "checked", 1));    // (from the program: nothing is told)
    CHECK_EQ(fin_widget_get(check, "checked"), 1.0);
    CHECK(!fin_widget_set(button, "volume", 1));
    CHECK(std::string(fin_error()) == std::string("Button.volume: there is no such field here"));
    CHECK(!fin_widget_set(root, "text", 1));
    CHECK(fin_widget_set_text(radio, "text", "a"));
    CHECK(told.empty());

    fin_test_frame(0);
    Program::click(10, 10);
    CHECK((told == std::vector<std::string>{"1 0 0 0 "}));
    told.clear();
    Program::click(10, 30);
    CHECK((told == std::vector<std::string>{"2 1 0 0 ", "2 3 0 0 ", "2 2 0 0 "}));
    told.clear();
    Program::click(50, 50);
    CHECK((told == std::vector<std::string>{"3 1 0 0 ", "3 3 50 0 ", "3 2 0 0 "}));
    CHECK_EQ(fin_widget_get(slider, "value"), 0.5);
    told.clear();
    Program::click(10, 70);
    CHECK((told == std::vector<std::string>{"4 3 0 0 a"}));
    CHECK(fin_widget_choose(radio, "b"));
    CHECK_EQ(fin_widget_get(radio, "checked"), 0.0);
    told.clear();
    CHECK(fin_widget_do(check, "toggle", 0));
    CHECK(!fin_widget_do(check, "press", 0));
    CHECK_EQ(told.size(), std::size_t{3});

    // One that the program answers for: the widget's own part is there to be called.
    const int before = host.drawn;
    const long long mine = at(fin_widget_new("Button", FIN_CALL_EVENT | FIN_CALL_MEASURE | FIN_CALL_DRAW, 9), 80);
    fin_widget_set_text(mine, "text", "wide enough");
    CHECK(fin_own_measure(mine, -1).x > 0);
    fin_test_frame(1);
    CHECK(host.drawn > before);
    CHECK_EQ(fin_get(mine, FIN_NEEDED_SIZE).a, 108.0f);    // (80 by on_measure, and the padding)
    host.heard.clear();
    told.clear();
    Program::click(10, 90);
    CHECK((host.heard == std::vector<std::string>{"click 9"}));
    CHECK(told.empty());    // (on_event did not ask the widget)
    CHECK(!fin_own_event(mine));
    CHECK(fin_widget_calls(mine, 0) && !fin_widget_calls(root, 0));
    Program::click(10, 90);
    CHECK((told == std::vector<std::string>{"9 0 0 0 "}));

    // A field counts in characters.
    const long long name = at(fin_widget_new("TextInput", 0, 11), 100);
    CHECK(fin_widget_set_text(name, "text", "\xE6\x97\xA5\xE6\x9C\xAC go"));
    CHECK(fin_field_select(name, 1, 2));
    CHECK_EQ(fin_field_get(name, FIN_FIELD_BEGIN), 1);
    CHECK_EQ(fin_field_get(name, FIN_FIELD_CARET), 2);
    CHECK(std::string(fin_field_text(name, FIN_FIELD_SELECTED)) == std::string("\xE6\x9C\xAC"));
    told.clear();
    CHECK(fin_field_insert(name, "x"));
    CHECK((told == std::vector<std::string>{"11 1 0 0 ", "11 3 0 0 \xE6\x97\xA5x go"}));
    CHECK(fin_widget_do(name, "undo", 0) && !fin_widget_do(name, "undo", 0));
    told.clear();
    CHECK(fin_widget_do(name, "submit", 0));
    CHECK((told == std::vector<std::string>{"11 2 0 0 ", "11 4 0 0 \xE6\x97\xA5\xE6\x9C\xAC go"}));
    const long long turn = at(fin_widget_new("DragNumber", 0, 12), 120);
    told.clear();
    CHECK(fin_widget_do(turn, "step", 3));
    CHECK((told == std::vector<std::string>{"12 1 0 0 ", "12 3 300 0 "}));
    CHECK(fin_widget_do(turn, "type", 0));
    CHECK_EQ(fin_field_get(turn, FIN_FIELD_TYPING), 1);

    // A text of parts, with a link.
    const long long rich = at(fin_widget_new("RichText", 0, 13), 140);
    CHECK(fin_widget_set_text(rich, "markup", "a **b** [c](u)"));
    CHECK(std::string(fin_rich_text(rich)) == std::string("a b c"));
    CHECK(fin_rich_clear(rich) && std::string(fin_widget_text(rich, "markup")).empty());
    CHECK(fin_rich_add(rich, "wrong", FIN_SPAN_WAVY | FIN_SPAN_BOLD, 0, 0, 0xFF0000FF, 0, nullptr, "it"));
    CHECK(fin_rich_add(rich, " right", 0, 0x00FF00FF, 0, 0, 20, "monospace", nullptr));
    CHECK(std::string(fin_rich_text(rich)) == std::string("wrong right"));
    CHECK(fin_rich_links(rich, 1) && !fin_rich_links(name, 1));
    fin_focus(rich);
    told.clear();
    fin_event enter{};
    enter.kind = FIN_IN_KEY_DOWN;
    enter.key = fin_key("enter");
    fin_test_send(&enter);
    CHECK((told == std::vector<std::string>{"13 5 0 0 it"}));

    // A picture of a bitmap that is freed.
    const long long picture = at(fin_widget_new("Picture", 0, 10), 90);
    const int bitmap = fin_bitmap_new(8, 4, 1);
    CHECK(fin_widget_set_bitmap(picture, bitmap));
    CHECK_EQ(fin_own_measure(picture, -1).x, 8.0f);
    fin_bitmap_free(bitmap);
    fin_test_frame(2);
    CHECK_EQ(fin_own_measure(picture, -1).x, 0.0f);

    CHECK(fin_control_destroy(button));
    CHECK_EQ(host.gone[1], 1);
    CHECK(!fin_widget_set_text(button, "text", "gone"));
    fin_widget_callback(nullptr);
}
