"""Finlet's C API as the module _finlet: Snakehead reads this file, and cffi builds it for CPython.

The declarations are capi/finlet.h's, kept the same by tools/check_capi.py. The last ones are the
functions of the widgets that Finlet calls (finlet/control.py and app.py).
"""

from cffi import FFI

ffibuilder = FFI()
ffibuilder.cdef("""
typedef struct { float x, y; } fin_vec2;
typedef struct { float a, b, c, d; } fin_four;     /* x, y, width, height; or left, top, right, bottom */
typedef struct { int font; float size; unsigned int color; } fin_text_look;

enum { FIN_RENDERER_AUTO, FIN_RENDERER_OPENGL, FIN_RENDERER_DIRECT3D11, FIN_RENDERER_VULKAN };

/* ---- what a control is told ---- */

enum {
    FIN_ENTER, FIN_EXIT, FIN_DOWN, FIN_UP, FIN_CLICK, FIN_DRAG, FIN_CANCEL, FIN_WHEEL, FIN_DRAG_START,
    FIN_LONG_PRESS, FIN_DRAG_ENTER, FIN_DRAG_OVER, FIN_DRAG_LEAVE, FIN_DROP, FIN_DRAG_END, FIN_FOCUS,
    FIN_BLUR, FIN_KEY, FIN_KEY_UP, FIN_CONFIRM, FIN_DISMISS, FIN_TEXT, FIN_COMPOSITION,
    FIN_FILES_OVER, FIN_FILES_LEAVE, FIN_FILES_DROP    /* files from outside; text: paths, a line each */
};
enum { FIN_CAPTURE, FIN_TARGET, FIN_BUBBLE };

typedef struct {
    int kind, phase, window;
    int pointer_kind;              /* 0 the mouse, 1 a finger, 2 a pen */
    int button;                    /* 1 left, 2 right, 3 middle */
    int clicks, mods, key, codepoint;
    int repeat, precise, accepted;
    int cursor, selection;         /* of a composition, in characters */
    float x, y;                    /* in the control's space */
    float start_x, start_y;
    float delta_x, delta_y;
    float pressure;
    double time;
    long long pointer, target, source, payload;
    const char *text;
} fin_event;

/* What a control asks its callbacks for (fin_control_new); without, Finlet's own. */
enum {
    FIN_CALL_EVENT = 1, FIN_CALL_MEASURE = 2, FIN_CALL_WRAPS = 4, FIN_CALL_ARRANGE = 8,
    FIN_CALL_DRAW = 16, FIN_CALL_DRAW_OVER = 32, FIN_CALL_HAS_POINT = 64, FIN_CALL_CAPTURE = 128
};
/* What happens to the program: a window's close button (1: the program decides), a window that
   is gone, each frame before it is drawn, and a window that the user turned away from.
   FIN_APP_STEP: see fin_run. */
enum { FIN_APP_CLOSE, FIN_APP_CLOSED, FIN_APP_FRAME, FIN_APP_LEFT, FIN_APP_STEP };

/* `user` is the number given with the control or the shortcut. `width` below 0: not limited. */
void fin_callbacks(
    int (*event)(long long control, long long user, const fin_event *e),
    fin_vec2 (*measure)(long long control, long long user, float width),
    void (*arrange)(long long control, long long user, float x, float y, float width, float height),
    void (*draw)(long long control, long long user, float width, float height, int over),
    int (*has_point)(long long control, long long user, float x, float y),
    void (*destroyed)(long long control, long long user),
    int (*shortcut)(long long shortcut, long long user, int window),
    int (*app)(int what, int window));

/* ---- the program ---- */

int fin_open(const char *title, float width, float height, int renderer);
int fin_open_test(float width, float height, float scale);
/* In a callback: from there on the functions find no program and nothing but `destroyed` is called;
 * the rest goes when the callbacks have returned, and another program can be made after that. */
void fin_end(void);
/* Waits at most `wait` seconds (below 0: no limit), handles what came and draws. 0: it ended. */
int fin_step(double wait);
/* In a browser, which has the loop: does not return, and calls `app` with FIN_APP_STEP for each step
 * until that gives 0. Elsewhere it returns 0: the program loops with fin_step. */
int fin_run(void);
void fin_animate(void);
void fin_quit(void);
double fin_now(void);
const char *fin_renderer_name(void);
/* Why the last call that can say so failed. */
const char *fin_error(void);

/* Without windows: gives an event (`kind` a FIN_IN_) as the system would; whether it was taken. */
enum {
    FIN_IN_MOVE, FIN_IN_DOWN, FIN_IN_UP, FIN_IN_LEAVE, FIN_IN_WHEEL, FIN_IN_KEY_DOWN, FIN_IN_KEY_UP,
    FIN_IN_TEXT, FIN_IN_COMPOSITION, FIN_IN_RESIZE, FIN_IN_FILES_OVER, FIN_IN_FILES_LEAVE,
    FIN_IN_FILES_DROP
};
int fin_test_send(const fin_event *e);
int fin_test_frame(double now);
int fin_test_triangles(int window);
/* From now on popups may be windows, on a screen that is there from window 0. */
void fin_test_screen(float x, float y, float width, float height);

/* ---- windows ---- */

/* Not resizable; without a title bar; a menu or a tooltip of its parent, that takes no focus (only
   where fin_can_popup says so); a panel of its parent, which it stays above. */
enum { FIN_WINDOW_FIXED = 1, FIN_WINDOW_PLAIN = 2, FIN_WINDOW_POPUP = 4, FIN_WINDOW_TOOL = 8 };
int fin_window_open(const char *title, float x, float y, float width, float height, int parent, int flags);
int fin_window_close(int window);
int fin_window_exists(int window);
void fin_window_title(int window, const char *title);
void fin_window_place(int window, float x, float y, float width, float height);
void fin_window_focus(int window);
fin_vec2 fin_window_size(int window);
int fin_can_popup(void);
/* Whether there can be windows beside the main one. */
int fin_can_open(void);
/* Whether windows can be put anywhere, and fin_window_map knows where they are. */
int fin_can_place(void);
/* Turns a point of one window into the same place of the screen in another's. 0: nobody knows. */
int fin_window_map(int from, int to, fin_vec2 *at);
/* The part of the screen that a window's popups may use, in the window's space. */
fin_four fin_window_work_area(int window);
float fin_window_scale(int window);
void fin_window_clear_color(unsigned int color);
int fin_window_save_picture(int window, const char *path);

/* ---- controls ---- */

enum {
    FIN_LAYOUT_PLACE, FIN_LAYOUT_PANEL, FIN_LAYOUT_FLEX, FIN_LAYOUT_GRID, FIN_LAYOUT_CENTER,
    FIN_LAYOUT_SCROLL, FIN_LAYOUT_CUSTOM
};
/* Set with fin_set and read with fin_get: the numbers in a, b, c, d. */
enum {
    FIN_POSITION, FIN_SIZE, FIN_MIN_SIZE,
    FIN_MAX_SIZE,                    /* below 0: no limit */
    FIN_ANCHOR,                      /* fractions; a below 0: none */
    FIN_OFFSET, FIN_VISIBLE, FIN_GROW, FIN_SHRINK,
    FIN_BASIS,                       /* below 0: none */
    FIN_ALIGN_SELF, FIN_JUSTIFY_SELF, FIN_DIRECTION, FIN_JUSTIFY, FIN_ALIGN, FIN_WRAP, FIN_COLUMNS,
    FIN_SCROLL_AXES, FIN_SCROLL, FIN_Z, FIN_SCALE, FIN_PIVOT, FIN_OPACITY, FIN_CLIPS,
    FIN_TAKES_POINTER,
    FIN_CURSOR,                      /* below 0: none */
    FIN_DISABLED, FIN_MODAL, FIN_FOCUSABLE,
    FIN_DESIGN_SIZE,                 /* 0, 0: none */
    FIN_PLACE,                       /* the position, now, without a layout */
    FIN_SHIFT,                       /* how far from its place it is drawn */
    /* read only */
    FIN_RECT = 64, FIN_CONTENT_RECT, FIN_WINDOW_RECT, FIN_NEEDED_SIZE, FIN_VIEW_SIZE,
    FIN_CONTENTS_SIZE, FIN_MAX_SCROLL, FIN_SHOWN
};
long long fin_control_new(int layout, int calls, long long user);
int fin_control_exists(long long control);
int fin_control_destroy(long long control);
int fin_control_add(long long parent, long long child, int index);    /* below 0: last */
int fin_control_detach(long long control);
long long fin_control_parent(long long control);
int fin_set(long long control, int what, float a, float b, float c, float d);
fin_four fin_get(long long control, int what);
void fin_mark_layout(long long control);
int fin_place(long long control, float x, float y, float width, float height);    /* in `arrange` */
fin_vec2 fin_to_window(long long control, float x, float y);
fin_vec2 fin_from_window(long long control, float x, float y);
int fin_reveal(long long scroll, long long inside);
int fin_scroll_to_end(long long scroll);     /* as it is after the next layout */
int fin_root_add(long long control, int window);
int fin_root_remove(long long control);
int fin_window_of(long long control);     /* below 0: it is not shown */

/* ---- widgets ---- */

/* A control that is one of the widgets in C++ (widgets.hpp), by the name it has in a file: "Button". What
 * `calls` names (FIN_CALL_) the program answers itself, and the widget the rest. In a callback the
 * three `fin_own_` functions do what the widget itself does there (for any other control: what
 * Finlet does for it). Files from outside are always told. */
long long fin_widget_new(const char *kind, int calls, long long user);
int fin_widget_calls(long long control, int calls);    /* from now on */
int fin_own_event(long long control);
fin_vec2 fin_own_measure(long long control, float width);
void fin_own_draw(long long control);
/* A field, by its name in a file: a flag (0 or 1) or a number, or a text or a choice's name. To set one
 * to what it is does nothing. 0: see fin_error. */
int fin_widget_set(long long control, const char *field, double value);
int fin_widget_set_text(long long control, const char *field, const char *text);
double fin_widget_get(long long control, const char *field);
const char *fin_widget_text(long long control, const char *field);
/* Of a "Picture" or "PictureButton"; 0: none. */
int fin_widget_set_bitmap(long long control, int bitmap);
/* The choice of a "RadioButton"'s group, which it has alone: the program keeps those of several the same. Or a
 * text of the user's own, for a "ComboBox". */
int fin_widget_choose(long long control, const char *value);
/* Does as the user would: "press", "toggle", "choose" (a number); in a field "submit", "undo", "redo",
 * "copy", "cut", "step" (so many steps) and "type" (into a number that is dragged); in a list "activate" (a
 * row), "up", "down", "page_up", "page_down", "home" and "end"; in a "Dropdown" or "ComboBox" "choose" and "open";
 * in a "MenuBar" "open" (a title) and "next" (1 or -1); a "Layer" or "Dialog" "close", and that one "cancel";
 * a "Tabs" "choose", a "Collapsing" "toggle", and an "InnerWindow" "front". 0: it did not. */
int fin_widget_do(long long control, const char *what, double value);
/* What a widget tells: it was pressed; an edit begins and ends; its value is another, in `a` (and `b`)
 * or `text`; a field's text was entered; a link was followed. Of a list: the choice is another (CHANGE, the
 * row in `a`), a double click or Enter on the row `a` (ACTIVATE; `b`: where the click was in it, else below 0),
 * a click on it (PICK), and it was dragged to the place `b` (MOVE). Of a tree: the user opened or closed the
 * node `a` (OPEN). Of a "Dropdown" or "ComboBox": another is chosen (CHANGE; -1: a text of the user's own), and it
 * is about to open (OPEN), as the title `a` of a "MenuBar" is. A "Layer" was closed, or a "Dialog" by Escape or with
 * its window, or the cross of a "TabPage" or an "InnerWindow" was pressed (CLOSED). A line of a "Split" was moved,
 * another page of a "Tabs" is chosen, and a "Collapsing" was opened or closed (CHANGE). */
enum { FIN_TOLD_PRESS, FIN_TOLD_EDIT_BEGIN, FIN_TOLD_EDIT_END, FIN_TOLD_CHANGE, FIN_TOLD_SUBMIT, FIN_TOLD_LINK,
       FIN_TOLD_ACTIVATE, FIN_TOLD_PICK, FIN_TOLD_MOVE, FIN_TOLD_OPEN, FIN_TOLD_CLOSED };
void fin_widget_callback(void (*told)(long long control, long long user, int what, double a, double b,
                                      const char *text));

/* What only a field for text or a number has. Places in the text are counted in characters: the caret,
 * and the first and the last of the selection. */
enum { FIN_FIELD_CARET, FIN_FIELD_BEGIN, FIN_FIELD_END, FIN_FIELD_TYPING };
enum { FIN_FIELD_SELECTED, FIN_FIELD_COMPOSITION, FIN_FIELD_SHOWN };
int fin_field_get(long long control, int what);
const char *fin_field_text(long long control, int what);
int fin_field_select(long long control, int begin, int end);
int fin_field_insert(long long control, const char *text);    /* as the user types it */

/* The parts of a "RichText", in place of its "markup". `look`: FIN_SPAN_ added up; a colour of 0, a size of
 * 0 and a null text are the style's. Without a program that takes the links (`links` 0), one opens as a URL. */
enum {
    FIN_SPAN_BOLD = 1, FIN_SPAN_ITALIC = 2, FIN_SPAN_CODE = 4, FIN_SPAN_STRIKE = 8, FIN_SPAN_UNDERLINE = 16,
    FIN_SPAN_WAVY = 32
};
int fin_rich_clear(long long control);
int fin_rich_add(long long control, const char *text, int look, unsigned int color, unsigned int background,
                 unsigned int underline_color, float size, const char *family, const char *link);
int fin_rich_links(long long control, int links);
const char *fin_rich_text(long long control);    /* all of it, without how it looks; until the next call */

/* The rows of a "ListView" or a "TreeView" (its fields: "multiple", "row_height", "wrap", "follow"). First what
 * they are, from the row `first` on (0: all): fin_list_cut takes those out, then each is added, and
 * fin_list_changed says that this is done. The nodes of a tree come in the order in which an open tree
 * shows them, each `depth` deep, and have their number from that; a change is all of them again.
 * The first three functions are also for what a "Dropdown" or a "ComboBox" has to choose from. */
int fin_list_cut(long long control, int first);
int fin_list_add(long long control, const char *text);
int fin_tree_add(long long control, const char *text, int depth, int open);    /* its number, or -1 */
int fin_list_changed(long long control, int first);
/* Or the program has the rows: it is asked how many there are, how wide they are at least and, with "wrap", how
 * high each is in this width; and draws them. `fin_list_own_row` and `fin_list_own_height` are what the
 * list itself does. */
enum { FIN_ROWS_COUNT, FIN_ROWS_WIDTH, FIN_ROWS_HEIGHT };
void fin_list_callback(double (*ask)(long long control, long long user, int what, int row, double width),
                       void (*draw)(long long control, long long user, int row, float x, float y, float width,
                                    float height, long long states));
int fin_list_by_program(long long control, int on);
void fin_list_own_row(long long control, int row, float x, float y, float width, float height, long long states);
float fin_list_own_height(long long control, int row, float width);
/* Whether the user may drag rows to other places, and whether a click picks one (then nothing is activated). */
int fin_list_allow(long long control, int moves, int picks);
/* The rows chosen, in order; and the one that the keys go on from, or -1. */
int fin_list_count(long long control);
int fin_list_chosen(long long control, int n);    /* the nth of them; -1: so many are not chosen */
int fin_list_current(long long control);
int fin_list_set_chosen(long long control, const int *rows, int count, int current);
int fin_list_choose(long long control, int row, int keep, int extend);    /* as the user does it */
int fin_list_reveal(long long control, int row);
int fin_list_row_at(long long control, float y);    /* -1 above the first, the count or more below the last */
float fin_list_row_top(long long control, int row);
long long fin_list_rows(long long control);    /* the control that all the rows are drawn on */
int fin_tree_node(long long control, int row);    /* the number of the one in a row, or -1 */
int fin_tree_open(long long control, int node, int open);

/* ---- menus and what else opens ---- */

/* A menu is put together item by item, each `depth` menus deep, under the last one before it that has
 * FIN_ITEM_MENU. Each gets its number, from 0. A text of "-" is a line between items. Then it goes to
 * the control that shows it: a "MenuButton", or a title of a "MenuBar" (by its place), or a "Layer"
 * (fin_layer_menu). That one is told when an item is pressed. (A MenuBar here takes no keys: see
 * fin_shortcut.) */
enum { FIN_ITEM_CHECKED = 1, FIN_ITEM_OFF = 2, FIN_ITEM_MENU = 4 };
int fin_menu_add(const char *text, const char *shortcut, int depth, int flags);    /* its number, or -1 */
int fin_menu_give(long long control, int title);
void fin_menu_callback(void (*pressed)(long long control, int item));    /* the control may be gone by then */
long long fin_menu_title(long long bar, const char *text);    /* a new title: a control */
int fin_menu_opened(long long bar);         /* the title whose menu is open, or -1 */
long long fin_menu_layer(long long bar);    /* and the layer of that menu, or 0 */

/* A "Layer" covers a window, and a press beside its popups closes it; a "Dialog" shades the window. */
int fin_popup_open(long long control, int window);
/* Puts a control, or the menu that was put together, below a rectangle of the window, or beside it. */
int fin_layer_put(long long layer, long long control, float x, float y, float width, float height, int beside);
int fin_layer_menu(long long layer, float x, float y, float width, float height);
int fin_layer_depth(long long layer);    /* how many popups are open; then one of them: */
long long fin_layer_popup(long long layer, int i);
int fin_layer_window(long long layer, int i);    /* its own window, or 0 */
fin_vec2 fin_layer_place(long long layer, int i);    /* and where that is, in the layer's window */
long long fin_layer_line(long long layer, int i, int line);    /* an item of a menu, lines between not counted */
int fin_layer_active(long long layer);    /* the menu that has the keys, or -1 */
/* A control inside a widget: where the content of a "Dialog", a "Collapsing" or an "InnerWindow" goes, and
 * the buttons of the first; and the line that opens the second. 0: it has none. */
enum { FIN_PART_BODY, FIN_PART_BUTTONS, FIN_PART_HEADER };
long long fin_widget_part(long long control, int part);
/* A line at the bottom of a window that goes by itself; and what shows when the mouse rests on a control. */
long long fin_toast(const char *text, double seconds, int window);
int fin_set_tooltip(long long control, const char *text);

/* ---- panes ---- */

/* The panes of a "Split": see Split::add_pane. */
int fin_split_add(long long split, long long pane, double weight, double size);
int fin_split_set(long long split, int i, double weight, double size);
enum { FIN_PANE_WEIGHT, FIN_PANE_SIZE, FIN_PANE_SHOWN };    /* the last: what it got at the last layout */
double fin_split_get(long long split, int i, int what);
int fin_split_drag(long long split, int i, float by);    /* the line after a pane, as the user does it */
/* The pages of a "Tabs", each a "TabPage": before the one at `index`, or last (-1). To remove one destroys it. */
int fin_tabs_add(long long tabs, long long page, int index);
int fin_tabs_remove(long long tabs, long long page);
fin_vec2 fin_tabs_spot(long long tabs, int i);    /* a tab's x and its width */
/* Whether a "TabPage" or an "InnerWindow" has a cross: it tells, and the program closes it. */
int fin_closable(long long control, int on);
int fin_inner_pull(long long control, int dx, int dy, float x, float y);    /* InnerWindow::pull */
/* What a "ZoomView" shows, in place of what it had; and another zoom, with a place of it left where it is. */
int fin_zoom_show(long long control, long long content);
int fin_zoom_at(long long control, double zoom, double x, double y);
/* For a container of the program's own, while it draws: a line between panes, and a strip of tabs. */
void fin_draw_divider(long long control, int upright);
void fin_draw_tabs(long long control, const long long *pages, int count, int selected, float top, float room);
fin_vec2 fin_tab_spot(long long control, const long long *pages, int count, float room, int i);

/* ---- motion ---- */

enum { FIN_EASE_LINEAR, FIN_EASE_IN, FIN_EASE_OUT, FIN_EASE_IN_OUT, FIN_EASE_OVERSHOOT, FIN_EASE_BOUNCE, FIN_EASE_SPRING };
/* Moves FIN_OPACITY, FIN_SCALE, FIN_SHIFT, FIN_POSITION, FIN_SIZE or FIN_MIN_SIZE of a control from what it
 * has now to a, b, in place of what moved the same before. With `what` below 0 it moves nothing itself, and
 * each step is told, from 0 to 1. `times` 0: until it is stopped; `back`: every second time goes backwards.
 * Gives its number, or 0. It ends with the control, too, and then nothing is told. */
long long fin_motion_start(long long control, int what, float a, float b, double seconds, int ease, double delay,
                           int times, int back);
int fin_motion_stop(long long motion);
void fin_motion_callback(void (*moved)(long long motion, double way, int over));
/* 0: everything is at its end at once. It starts as the user has it in the system. */
void fin_motion_allow(int on);
float fin_ease(int ease, float t);

/* ---- styles ---- */

enum { FIN_STYLE_NUMBER, FIN_STYLE_LENGTH, FIN_STYLE_SIDES, FIN_STYLE_PAIR, FIN_STYLE_COLOR,
       FIN_STYLE_BACKGROUND, FIN_STYLE_FONT };
int fin_name(const char *text);
int fin_declare_value(const char *name, int kind, int layout);
int fin_declare_part(const char *name);
long long fin_declare_state(const char *name);
int fin_declare_type(const char *name, int base);
int fin_set_type(long long control, int type);
int fin_set_classes(long long control, const char *names);
int fin_set_state(long long control, long long state, int on);
long long fin_states(long long control);
int fin_style_set_number(long long control, int name, float value);
int fin_style_set_sides(long long control, int name, float left, float top, float right, float bottom);
int fin_style_set_color(long long control, int name, unsigned int color);
int fin_style_set_font(long long control, int name, int font);
/* From JSON, as in a theme; for a gradient or a shadow: {"gradient": ["#4060ff", "#20308f"], "to": [1, 0]},
 * {"color": "#00000060", "offset": [0, 4], "blur": 12}. 0: see fin_error. */
int fin_style_set_json(long long control, int name, const char *json);
int fin_style_clear(long long control, int name);
/* `states` below 0: as it is now. */
float fin_style_number(long long control, int name, int part, long long states, float fallback);
unsigned int fin_style_color(long long control, int name, int part, long long states, unsigned int fallback);
fin_four fin_style_sides(long long control, int name, int part, long long states);
fin_text_look fin_style_text(long long control, int part, long long states);
/* For an inspector. The innermost control at a point of a window, of the roots with a z below
   `below`; and as text what a selector would call it, and its style values (inspect.hpp). */
long long fin_control_at(int window, float x, float y, int below);
const char *fin_selector_of(long long control);
const char *fin_style_explain(long long control);
int fin_theme_default(int light, int look);     /* look: 0 tide, 1 slate, 2 coral */
int fin_theme_parse(const char *json, int base);     /* 0: see fin_error */
void fin_theme_picture(const char *name, int bitmap);
int fin_set_theme(long long control, int theme);     /* control 0: the program's */
int fin_set_style_parent(long long root, long long control);

/* ---- input ---- */

int fin_focus(long long control);
void fin_clear_focus(int window);
long long fin_focused(int window);
int fin_focus_next(int window, int back);
int fin_capture(long long control, long long pointer);
void fin_release(long long control, long long pointer);
int fin_start_drag(long long control, long long payload, long long pointer);
int fin_cancel_drag(long long pointer);
long long fin_hovered(long long pointer);
/* Where the pointer is, in the control's space, in `at`. 0: it is not over the window. */
int fin_pointer_at(long long control, long long pointer, fin_vec2 *at);
void fin_text_input(long long control, int kind, float x, float y, float width, float height);
void fin_text_input_end(long long control);
void fin_copy(const char *text);
int fin_paste(long long control);
/* Pictures. `fin_asked_bitmap` has the answer a little later, once: -1 not yet, 0 there is none. */
int fin_copy_bitmap(int bitmap);
void fin_ask_bitmap(int window);
int fin_asked_bitmap(int smooth);
/* `scope` 0: anywhere. */
long long fin_shortcut(int character, int key, int mods, long long scope, long long user);
int fin_shortcut_remove(long long shortcut);
int fin_key(const char *name);     /* "f5", "delete"; 0: no such key */
const char *fin_key_name(int key);

/* ---- the system ---- */

/* `filters`: "Pictures|*.png;*.jpg|All files|*.*". NULL when the user gave up. */
enum { FIN_ASK_FILE, FIN_ASK_FILES, FIN_ASK_FOLDER };
/* `folder`: to start in, or "". Files are one per line. */
const char *fin_ask_open(int window, int what, const char *title, const char *folder, const char *filters);
const char *fin_ask_save(int window, const char *title, const char *folder, const char *name, const char *extension,
                         const char *filters);
/* A browser has no such dialog that waits. There fin_browse asks for a file, or several (`accept`:
 * ".png,.jpg", or "" for any) and returns 1 at once. In some later step fin_browsed gives the paths of
 * the copies, one per line, one time, and null before. fin_download gives the user a file of the program's own. Elsewhere these
 * three return 0 and do nothing. */
int fin_in_browser(void);
int fin_browse(const char *accept, int several);
const char *fin_browsed(void);
int fin_download(const char *path);
int fin_open_url(const char *url);

/* ---- text ---- */

int fin_font_load(const char *path, int face);
int fin_font_decode(const void *file, int size, int face);     /* a font file's bytes, copied */
int fin_font_family(const char *name, int font);
int fin_font_default(void);
float fin_font_baseline(int font, float size);
float fin_text_width(int font, float size, const char *text);
int fin_text_offset(int font, float size, const char *text, float x);     /* in bytes */
fin_vec2 fin_text_size(int font, float size, const char *text, float wrap);
/* Each line's first and end byte, in `out`, up to `room` numbers. How many lines there are. */
int fin_text_lines(int font, float size, const char *text, float wrap, int *out, int room);

/* ---- drawing: in `draw`, in the control's space ---- */

void fin_draw_save(void);
void fin_draw_restore(void);
void fin_draw_move(float x, float y);
void fin_draw_zoom(float scale);
void fin_draw_fade(float opacity);
void fin_draw_clip(float x, float y, float width, float height);
void fin_draw_unclip(void);
void fin_draw_rect(float x, float y, float width, float height, float radius, unsigned int color);
/* Colours one after the other along a line, from one point of the rectangle to another: 0, 0 is its top left
 * corner, 1, 1 the bottom right. 2 to 4 of them; `at`: where on the line, 0 to 1, or null for evenly. */
void fin_draw_gradient(float x, float y, float width, float height, float radius, const unsigned int *colors,
                       const float *at, int count, float from_x, float from_y, float to_x, float to_y);
/* What a rectangle keeps from the light, `blur` wide at its edges: to draw before the rectangle. */
void fin_draw_shadow(float x, float y, float width, float height, float radius, float blur, unsigned int color);
void fin_draw_frame(float x, float y, float width, float height, float radius, float line, unsigned int color);
void fin_draw_line(float x0, float y0, float x1, float y1, float line, unsigned int color);
/* `points`: x and y of each. */
void fin_draw_lines(const float *points, int count, float line, unsigned int color, int closed);
/* Smoothly through all the points; and a cubic Bezier curve: its ends are the first and the last. */
void fin_draw_smooth(const float *points, int count, float line, unsigned int color, int closed);
void fin_draw_curve(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, float line,
                    unsigned int color);
void fin_draw_shape(const float *points, int count, unsigned int color);
void fin_draw_bitmap(int bitmap, float x, float y, float width, float height, unsigned int tint);
void fin_draw_bitmap_part(int bitmap, float x, float y, float width, float height, float from_x, float from_y,
                          float from_width, float from_height, unsigned int tint);
void fin_draw_box(long long control, float x, float y, float width, float height, int part, long long states);
void fin_draw_focus_ring(long long control, float x, float y, float width, float height);
float fin_draw_text(int font, float size, const char *text, float x, float baseline, unsigned int color);
enum { FIN_START, FIN_MIDDLE, FIN_STOP };
enum { FIN_TEXT_WRAP = 1, FIN_TEXT_CLIP = 2, FIN_TEXT_SHORTEN = 4 };
void fin_draw_text_box(int font, float size, const char *text, float x, float y, float width, float height,
                       unsigned int color, int align_x, int align_y, int flags);

/* ---- bitmaps: pixels that a program changes ---- */

enum { FIN_BLEND_NORMAL, FIN_BLEND_ERASE, FIN_BLEND_MULTIPLY, FIN_BLEND_SCREEN, FIN_BLEND_ADD,
       FIN_BLEND_REPLACE };
/* `smooth` 0: big square pixels when it is drawn larger. */
int fin_bitmap_new(int width, int height, int smooth);
int fin_bitmap_load(const char *path, int smooth);
int fin_bitmap_decode(const void *file, int size, int smooth);
int fin_bitmap_save(int bitmap, const char *path);     /* PNG */
const char *fin_bitmap_base64(int bitmap);     /* that PNG as text, until this is called again; or null */
int fin_bitmap_from_base64(const char *text, int smooth);
int fin_bitmap_free(int bitmap);
int fin_bitmap_width(int bitmap);
int fin_bitmap_height(int bitmap);
unsigned int fin_bitmap_pixel(int bitmap, int x, int y);
/* RGBA, a byte each, alpha not multiplied in. */
int fin_bitmap_read(int bitmap, int x, int y, int width, int height, void *pixels);
int fin_bitmap_write(int bitmap, int x, int y, int width, int height, const void *pixels);
void fin_bitmap_fill(int bitmap, int x, int y, int width, int height, unsigned int color, int blend);
void fin_bitmap_flood(int bitmap, int x, int y, unsigned int color, int tolerance);
/* The brush of the strokes that follow. */
void fin_brush(unsigned int color, float hardness, float spacing, float flow, int blend);
void fin_bitmap_dab(int bitmap, float x, float y, float diameter);
/* Returns what to give as `carry` for the next piece; 0 starts a stroke. */
float fin_bitmap_stroke(int bitmap, float x0, float y0, float diameter0, float x1, float y1, float diameter1,
                        float carry);
/* The same along a curve, which leaves and comes towards (cx, cy). */
float fin_bitmap_curve(int bitmap, float x0, float y0, float diameter0, float cx, float cy, float x1, float y1,
                       float diameter1, float carry);
void fin_bitmap_blend(int to, int x, int y, int from, int from_x, int from_y, int width, int height,
                      float opacity, int blend);
""")
ffibuilder.cdef("""
extern "Python" {
    int finlet_event(long long control, long long user, const fin_event *e);
    fin_vec2 finlet_measure(long long control, long long user, float width);
    void finlet_arrange(long long control, long long user, float x, float y, float width, float height);
    void finlet_draw(long long control, long long user, float width, float height, int over);
    int finlet_has_point(long long control, long long user, float x, float y);
    void finlet_destroyed(long long control, long long user);
    void finlet_told(long long control, long long user, int what, double a, double b, const char *text);
    int finlet_shortcut(long long shortcut, long long user, int window);
    int finlet_app(int what, int window);
    double finlet_ask_row(long long control, long long user, int what, int row, double width);
    void finlet_draw_row(long long control, long long user, int row, float x, float y, float width, float height,
                         long long states);
    void finlet_menu(long long control, int item);
    void finlet_moved(long long motion, double way, int over);
}
""")
ffibuilder.set_source(
    "_finlet",
    '#include "finlet.h"',
    libraries=["finlet_c"],
    include_dirs=["../capi"],
    library_dirs=["build"],
)

if __name__ == "__main__":
    import sys

    if len(sys.argv) == 3 and sys.argv[1] == "--emit":  # for CMakeLists.txt, which compiles it
        ffibuilder.emit_c_code(sys.argv[2])
    else:
        sys.exit("usage: finlet_build.py --emit FILE.c   (see README.md)")
